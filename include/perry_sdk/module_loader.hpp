#pragma once

#include <memory>
#include <string>
#include <vector>

#include "perry_sdk/facets.hpp"
#include "perry_sdk/types.hpp"

namespace perry::sdk {

struct LoadedModuleHandle;

struct InstalledModuleRecord {
    ModuleManifest manifest;
    std::string abi_error;
    bool loaded = false;
};

/// Discovers module manifests lazily without loading .so binaries into memory until needed.
/// Default installation ships ZERO modules; user/system search paths are configurable for tests.
class ModuleRegistry {
public:
    ModuleRegistry();
    ~ModuleRegistry();

    ModuleRegistry(const ModuleRegistry&) = delete;
    ModuleRegistry& operator=(const ModuleRegistry&) = delete;

    void set_search_paths(std::vector<std::string> paths);
    std::vector<std::string> search_paths() const;
    static std::string user_modules_dir();
    static std::string system_modules_dir();

    /// Scans search_paths for `<slug>/manifest.json` files without dlopen().
    void rescan();

    const std::vector<InstalledModuleRecord>& modules() const { return modules_; }
    const InstalledModuleRecord* find_module(const std::string& module_id_or_slug) const;

    /// Set enabled state in local metadata without deleting the module folder.
    bool set_module_enabled(const std::string& module_id, bool enabled);

    /// Validates and copies a local module folder into user_modules_dir() (100% offline).
    ModuleManifest install_from_local_dir(const std::string& source_dir, bool overwrite = true);

    /// Removes an installed module from user_modules_dir().
    bool uninstall_module(const std::string& module_id_or_slug);

    /// Lazily dlopen's a compatible module binary when opening hardware or simulator.
    IPeripheralModule* load_module_runtime(const std::string& module_id, std::string& out_error);
    void unload_all();

    /// Match a connected HID device against installed & enabled manifests.
    std::vector<std::string> find_matching_module_ids(const DiscoveredHidDevice& dev) const;

    /// Generate udev rules content covering every installed module's USB match rules.
    std::string generate_udev_rules() const;

private:
    std::vector<std::string> search_paths_;
    std::vector<InstalledModuleRecord> modules_;
    std::vector<std::unique_ptr<LoadedModuleHandle>> loaded_handles_;
};

}  // namespace perry::sdk
