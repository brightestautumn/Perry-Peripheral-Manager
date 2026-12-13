#include "perry_sdk/module_loader.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <unordered_set>

#include "perry_sdk/log.hpp"
#include "perry_sdk/storage.hpp"

namespace perry::sdk {

namespace fs = std::filesystem;

struct LoadedModuleHandle {
    std::string module_id;
    void* dl_handle = nullptr;
    IPeripheralModule* instance = nullptr;
    PerryDestroyModuleFn destroy_fn = nullptr;

    ~LoadedModuleHandle() {
        if (instance && destroy_fn) {
            destroy_fn(instance);
        }
        instance = nullptr;
        if (dl_handle) {
            dlclose(dl_handle);
            dl_handle = nullptr;
        }
    }
};

ModuleRegistry::ModuleRegistry() {
    search_paths_ = {user_modules_dir(), system_modules_dir()};
}

ModuleRegistry::~ModuleRegistry() {
    unload_all();
}

std::string ModuleRegistry::user_modules_dir() {
    return (fs::path(PerryStorage::default_data_dir()) / "modules").string();
}

std::string ModuleRegistry::system_modules_dir() {
    return "/usr/lib/perry/modules";
}

void ModuleRegistry::set_search_paths(std::vector<std::string> paths) {
    search_paths_ = std::move(paths);
}

std::vector<std::string> ModuleRegistry::search_paths() const {
    return search_paths_;
}

void ModuleRegistry::rescan() {
    modules_.clear();
    std::unordered_set<std::string> seen_ids;
    PerryStorage storage;

    for (const auto& root : search_paths_) {
        std::error_code ec;
        if (root.empty() || !fs::exists(root, ec) || !fs::is_directory(root, ec)) continue;

        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (!entry.is_directory(ec)) continue;
            fs::path manifest_path = entry.path() / "manifest.json";
            if (!fs::exists(manifest_path, ec)) continue;

            try {
                ModuleManifest m = load_module_manifest_file(manifest_path.string());
                if (!seen_ids.insert(m.id).second) continue;

                m.enabled = storage.is_module_enabled(m.id);
                InstalledModuleRecord rec;
                rec.manifest = std::move(m);
                if (!rec.manifest.is_abi_compatible()) {
                    rec.abi_error = "Incompatible sdk_abi '" + rec.manifest.sdk_abi +
                                    "' (core expects " + std::string(kSdkAbiString) + ")";
                    log_warn("modules", rec.manifest.id + ": " + rec.abi_error);
                }
                for (const auto& h : loaded_handles_) {
                    if (h->module_id == rec.manifest.id) {
                        rec.loaded = true;
                        break;
                    }
                }
                log_info("modules",
                         "Discovered module " + rec.manifest.id + " v" + rec.manifest.version +
                             " [" + std::string(to_string(rec.manifest.category)) + "]");
                modules_.push_back(std::move(rec));
            } catch (const std::exception& ex) {
                log_warn("modules", "Skipped invalid manifest in " + entry.path().string() + ": " +
                                        ex.what());
            }
        }
    }

    std::sort(modules_.begin(), modules_.end(), [](const auto& a, const auto& b) {
        return a.manifest.name < b.manifest.name;
    });
}

const InstalledModuleRecord* ModuleRegistry::find_module(const std::string& id_or_slug) const {
    for (const auto& rec : modules_) {
        if (rec.manifest.id == id_or_slug || rec.manifest.slug == id_or_slug) {
            return &rec;
        }
    }
    return nullptr;
}

bool ModuleRegistry::set_module_enabled(const std::string& module_id, bool enabled) {
    PerryStorage storage;
    storage.set_module_enabled(module_id, enabled);
    for (auto& rec : modules_) {
        if (rec.manifest.id == module_id) {
            rec.manifest.enabled = enabled;
            if (!enabled) {
                loaded_handles_.erase(
                    std::remove_if(loaded_handles_.begin(), loaded_handles_.end(),
                                   [&](const auto& h) { return h->module_id == module_id; }),
                    loaded_handles_.end());
                rec.loaded = false;
            }
            log_info("modules",
                     std::string(enabled ? "Enabled " : "Disabled ") + "module " + module_id);
            return true;
        }
    }
    return false;
}

ModuleManifest ModuleRegistry::install_from_local_dir(const std::string& source_dir,
                                                      bool overwrite) {
    fs::path src(source_dir);
    fs::path mf = src / "manifest.json";
    if (!fs::exists(mf)) {
        throw ManifestError("Selected folder does not contain a manifest.json file");
    }
    ModuleManifest parsed = load_module_manifest_file(mf.string());
    if (!parsed.is_abi_compatible()) {
        throw ManifestError("Module requires SDK ABI " + parsed.sdk_abi +
                            ", incompatible with Perry " + std::string(kSdkAbiString));
    }

    fs::path built_lib_src;
    if (!parsed.entry_library.empty()) {
        fs::path root_lib = src / parsed.entry_library;
        fs::path build_lib = src / "build" / parsed.entry_library;
        if (fs::exists(root_lib)) built_lib_src = root_lib;
        else if (fs::exists(build_lib)) built_lib_src = build_lib;
        else {
            throw ManifestError("Compiled module binary '" + parsed.entry_library +
                                "' not found. Build the module first: cmake -S \"" +
                                src.string() + "\" -B \"" + (src / "build").string() +
                                "\" && cmake --build \"" + (src / "build").string() + "\"");
        }
    }

    const std::string target_root = search_paths_.empty() ? user_modules_dir() : search_paths_.front();
    fs::path dst = fs::path(target_root) / parsed.slug;
    std::error_code ec;
    if (fs::exists(dst, ec)) {
        if (!overwrite) {
            throw ManifestError("Module already installed at " + dst.string());
        }
        // Unload if currently loaded before replacing binary
        loaded_handles_.erase(
            std::remove_if(loaded_handles_.begin(), loaded_handles_.end(),
                           [&](const auto& h) { return h->module_id == parsed.id; }),
            loaded_handles_.end());
        fs::remove_all(dst, ec);
    }

    fs::create_directories(dst, ec);
    for (const auto& entry : fs::directory_iterator(src, ec)) {
        std::string fname = entry.path().filename().string();
        if (fname == "build" || fname == ".git" || fname == ".cache") continue;
        fs::path target = dst / fname;
        if (entry.is_directory(ec)) {
            fs::copy(entry.path(), target,
                     fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        } else if (entry.is_regular_file(ec)) {
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing);
        }
    }
    if (!built_lib_src.empty()) {
        fs::path lib_dst = dst / parsed.entry_library;
        fs::create_directories(lib_dst.parent_path(), ec);
        fs::copy_file(built_lib_src, lib_dst, fs::copy_options::overwrite_existing);
    }

    parsed.install_dir = dst.string();
    log_info("modules", "Installed offline module '" + parsed.name + "' -> " + dst.string());
    rescan();
    return parsed;
}

bool ModuleRegistry::uninstall_module(const std::string& module_id_or_slug) {
    const auto* rec = find_module(module_id_or_slug);
    if (!rec) return false;
    const std::string id = rec->manifest.id;
    const std::string dir = rec->manifest.install_dir;

    loaded_handles_.erase(
        std::remove_if(loaded_handles_.begin(), loaded_handles_.end(),
                       [&](const auto& h) { return h->module_id == id; }),
        loaded_handles_.end());

    std::error_code ec;
    if (!dir.empty() && fs::exists(dir, ec)) {
        fs::remove_all(dir, ec);
        if (ec) {
            log_error("modules", "Failed removing " + dir + ": " + ec.message());
            return false;
        }
    }
    log_info("modules", "Uninstalled module " + id);
    rescan();
    return true;
}

IPeripheralModule* ModuleRegistry::load_module_runtime(const std::string& module_id,
                                                       std::string& out_error) {
    out_error.clear();
    for (const auto& h : loaded_handles_) {
        if (h->module_id == module_id) return h->instance;
    }

    const auto* rec = find_module(module_id);
    if (!rec) {
        out_error = "Module not installed: " + module_id;
        return nullptr;
    }
    if (!rec->manifest.enabled) {
        out_error = "Module is disabled: " + module_id;
        return nullptr;
    }
    if (!rec->abi_error.empty()) {
        out_error = rec->abi_error;
        return nullptr;
    }

    std::string lib_path = rec->manifest.resolved_entry_library_path();
    if (!fs::exists(lib_path)) {
        // Also check build/ inside module directory for developer local checkouts
        fs::path alt = fs::path(rec->manifest.install_dir) / "build" / rec->manifest.entry_library;
        if (fs::exists(alt)) {
            lib_path = alt.string();
        } else {
            out_error = "Module library not found: " + lib_path +
                        " (build the module before loading)";
            log_error("modules", out_error);
            return nullptr;
        }
    }

    void* dl = dlopen(lib_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!dl) {
        const char* dlerr = dlerror();
        out_error = std::string("dlopen failed for ") + lib_path + ": " + (dlerr ? dlerr : "unknown");
        log_error("modules", out_error);
        return nullptr;
    }

    auto abi_fn = reinterpret_cast<PerryModuleAbiFn>(dlsym(dl, "perry_module_abi"));
    auto create_fn = reinterpret_cast<PerryCreateModuleFn>(dlsym(dl, "perry_create_module"));
    auto destroy_fn = reinterpret_cast<PerryDestroyModuleFn>(dlsym(dl, "perry_destroy_module"));
    if (!abi_fn || !create_fn || !destroy_fn) {
        dlclose(dl);
        out_error = "Missing required Perry C-ABI exports in " + lib_path;
        log_error("modules", out_error);
        return nullptr;
    }

    ModuleAbiHeader hdr = abi_fn();
    if (hdr.sdk_abi_major != kSdkAbiMajor || hdr.sdk_abi_minor > kSdkAbiMinor) {
        dlclose(dl);
        out_error = "Binary ABI mismatch in " + module_id + ": got " +
                    std::to_string(hdr.sdk_abi_major) + "." + std::to_string(hdr.sdk_abi_minor);
        log_error("modules", out_error);
        return nullptr;
    }

    IPeripheralModule* inst = create_fn();
    if (!inst) {
        dlclose(dl);
        out_error = "perry_create_module() returned null for " + module_id;
        log_error("modules", out_error);
        return nullptr;
    }

    auto handle = std::make_unique<LoadedModuleHandle>();
    handle->module_id = module_id;
    handle->dl_handle = dl;
    handle->instance = inst;
    handle->destroy_fn = destroy_fn;
    loaded_handles_.push_back(std::move(handle));

    for (auto& m : modules_) {
        if (m.manifest.id == module_id) m.loaded = true;
    }
    log_info("modules", "Loaded runtime plugin " + module_id + " from " + lib_path);
    return inst;
}

void ModuleRegistry::unload_all() {
    loaded_handles_.clear();
    for (auto& m : modules_) m.loaded = false;
}

std::vector<std::string> ModuleRegistry::find_matching_module_ids(
    const DiscoveredHidDevice& dev) const {
    std::vector<std::string> ids;
    for (const auto& rec : modules_) {
        if (!rec.manifest.enabled || !rec.abi_error.empty()) continue;
        if (dev.matches_any(rec.manifest.matches)) {
            ids.push_back(rec.manifest.id);
        }
    }
    return ids;
}

std::string ModuleRegistry::generate_udev_rules() const {
    std::ostringstream oss;
    oss << "# Generated by perry-modctl sync-udev — scoped strictly to installed Perry modules\n";
    for (const auto& rec : modules_) {
        oss << "# Module: " << rec.manifest.name << " (" << rec.manifest.id << ")\n";
        for (const auto& r : rec.manifest.matches) {
            if (r.bus != "hid" && r.bus != "usb") continue;
            oss << "SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"";
            oss << std::hex;
            oss.width(4);
            oss.fill('0');
            oss << r.vid << "\", ATTRS{idProduct}==\"";
            oss.width(4);
            oss.fill('0');
            oss << r.pid << "\", MODE=\"0660\", TAG+=\"uaccess\"\n";

            oss << "SUBSYSTEM==\"usb\", ATTRS{idVendor}==\"";
            oss.width(4);
            oss.fill('0');
            oss << r.vid << "\", ATTRS{idProduct}==\"";
            oss.width(4);
            oss.fill('0');
            oss << r.pid << "\", MODE=\"0660\", TAG+=\"uaccess\"\n";
            oss << std::dec;
        }
    }
    return oss.str();
}

}  // namespace perry::sdk
