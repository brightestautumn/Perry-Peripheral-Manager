#include "phantom_air/device.hpp"
#include "phantom_air/storage.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <linux/hidraw.h>
#include <mutex>
#include <set>
#include <sstream>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace phantom_air {

namespace {

std::optional<std::string> read_trimmed_text(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.pop_back();
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.erase(s.begin());
    }
    return s;
}

std::optional<std::vector<std::uint8_t>> read_binary(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

std::optional<std::filesystem::path> usb_parent(const std::filesystem::path& device_link) {
    std::error_code ec;
    std::filesystem::path current = std::filesystem::weakly_canonical(device_link, ec);
    if (ec) {
        return std::nullopt;
    }
    for (std::filesystem::path p = current; !p.empty() && p != p.root_path(); p = p.parent_path()) {
        if (std::filesystem::exists(p / "idVendor", ec) &&
            std::filesystem::exists(p / "idProduct", ec)) {
            return p;
        }
    }
    return std::nullopt;
}

bool contains_report_id_7(const std::vector<std::uint8_t>& descriptor) {
    for (std::size_t i = 0; i + 1 < descriptor.size(); ++i) {
        if (descriptor[i] == 0x85 && descriptor[i + 1] == 0x07) {
            return true;
        }
    }
    return false;
}

bool same_hw_color_4bit(std::string_view a, std::string_view b) {
    try {
        auto [ar, ag, ab] = parse_hex_color(a);
        auto [br, bg, bb] = parse_hex_color(b);
        return quantized_inverted_nibble(ar) == quantized_inverted_nibble(br) &&
               quantized_inverted_nibble(ag) == quantized_inverted_nibble(bg) &&
               quantized_inverted_nibble(ab) == quantized_inverted_nibble(bb);
    } catch (...) {
        return a == b;
    }
}

std::string decode_inverted_rgb(int r_inv, int g_inv, int b_inv) {
    int r = (15 - (r_inv & 0x0F)) * 17;
    int g = (15 - (g_inv & 0x0F)) * 17;
    int b = (15 - (b_inv & 0x0F)) * 17;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
    return std::string(buf);
}

std::uint8_t desired_user_mask_for(const LightingSettings& lighting) {
    if (lighting_code_for(lighting.mode).single_user_color) return 0x01;
    std::uint8_t mask = static_cast<std::uint8_t>(lighting.user_color_mask & 0x7FU);
    return mask != 0 ? mask : 0x7F;
}

bool same_hw_lighting_mode(LightingMode a, LightingMode b) {
    if (a == b) return true;
    if (a == LightingMode::Off || b == LightingMode::Off) return false;
    auto ca = lighting_code_for(a);
    auto cb = lighting_code_for(b);
    return ca.mode == cb.mode && ca.extended == cb.extended &&
           ca.single_user_color == cb.single_user_color;
}

std::optional<std::array<std::string, kDpiStageCount>> live_color_slots_for_mode(
    const Profile& profile) {
    if (profile.lighting.mode == LightingMode::SingleStatic ||
        profile.lighting.mode == LightingMode::SingleBreathing) {
        std::array<std::string, kDpiStageCount> solid{};
        solid.fill(profile.lighting.color);
        return solid;
    }
    if (profile.lighting.mode == LightingMode::DpiStatic ||
        profile.lighting.mode == LightingMode::DpiBreathing) {
        std::array<std::string, kDpiStageCount> dpi_cols{};
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            dpi_cols[i] = profile.dpi_stages[i].color;
        }
        return dpi_cols;
    }
    return std::nullopt;
}

std::recursive_mutex& hid_process_mutex() {
    static auto* m = new std::recursive_mutex();
    return *m;
}

thread_local int g_hid_lock_depth = 0;
thread_local int g_hid_lock_fd = -1;

std::filesystem::path hid_lock_file_path(const DeviceInfo& info) {
    std::filesystem::path dir;
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) {
        dir = xdg;
    } else {
        dir = std::filesystem::temp_directory_path();
    }
    char name[96];
    std::snprintf(name, sizeof(name), "phantom-air-hid-%04x-%04x-%u.lock",
                  info.vendor_id, info.product_id, static_cast<unsigned>(::getuid()));
    return dir / name;
}

// Reentrant per-thread + cross-process advisory lock protecting 0x07 0x18 transactions.
class ScopedHidLock {
public:
    ScopedHidLock(const DeviceInfo& info, int fd, bool non_blocking = false) {
        if (fd < 0 || info.simulated) {
            locked_ = true;
            return;
        }
        if (non_blocking) {
            std::unique_lock<std::recursive_mutex> lk(hid_process_mutex(), std::try_to_lock);
            if (!lk.owns_lock()) return;
            if (!acquire_file_lock(info, true)) return;
            mutex_lock_ = std::move(lk);
            active_ = true;
            locked_ = true;
            return;
        }
        std::unique_lock<std::recursive_mutex> lk(hid_process_mutex());
        acquire_file_lock(info, false);
        mutex_lock_ = std::move(lk);
        active_ = true;
        locked_ = true;
    }

    ~ScopedHidLock() {
        if (!active_) return;
        --g_hid_lock_depth;
        if (g_hid_lock_depth == 0 && g_hid_lock_fd >= 0) {
            ::flock(g_hid_lock_fd, LOCK_UN);
            ::close(g_hid_lock_fd);
            g_hid_lock_fd = -1;
        }
    }

    ScopedHidLock(const ScopedHidLock&) = delete;
    ScopedHidLock& operator=(const ScopedHidLock&) = delete;

    bool locked() const { return locked_; }

private:
    bool acquire_file_lock(const DeviceInfo& info, bool non_blocking) {
        if (g_hid_lock_depth > 0) {
            ++g_hid_lock_depth;
            return true;
        }
        auto path = hid_lock_file_path(info);
        int lfd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (lfd < 0) {
            // If runtime dir isn't writable, fall back to in-process mutex protection only.
            ++g_hid_lock_depth;
            return true;
        }
        const int op = LOCK_EX | (non_blocking ? LOCK_NB : 0);
        while (::flock(lfd, op) < 0) {
            if (errno == EINTR) continue;
            ::close(lfd);
            return false;
        }
        g_hid_lock_fd = lfd;
        g_hid_lock_depth = 1;
        return true;
    }

    std::unique_lock<std::recursive_mutex> mutex_lock_;
    bool active_ = false;
    bool locked_ = false;
};

BlockMap build_lighting_writes(const Profile& profile, const BlockMap& live) {
    MemoryFragments frags = encode_lighting_fragment(profile);
    const auto user_cols = effective_user_colors(profile.lighting);
    const bool sync_stage_low_nibbles =
        (profile.lighting.mode == LightingMode::DpiStatic ||
         profile.lighting.mode == LightingMode::DpiBreathing);
    std::array<std::uint8_t, 18> packed{};
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        auto [ur, ug, ub] = parse_hex_color(user_cols[i]);
        auto [dr, dg, db] = parse_hex_color(profile.dpi_stages[i].color);
        std::array<int, 3> chs = {ur, ug, ub};
        std::array<int, 3> dpi_chs = {dr, dg, db};
        for (std::size_t c = 0; c < 3; ++c) {
            std::uint16_t abs = static_cast<std::uint16_t>(0x0020 + 3 * i + c);
            std::uint16_t blk = static_cast<std::uint16_t>((abs / kMemoryBlockSize) * kMemoryBlockSize);
            std::uint8_t lo = 0x00;
            if (sync_stage_low_nibbles) {
                lo = quantized_inverted_nibble(dpi_chs[c]);
            } else if (auto it = live.find(blk);
                       it != live.end() && static_cast<std::size_t>(abs - blk) < it->second.size()) {
                lo = static_cast<std::uint8_t>(it->second[abs - blk] & 0x0FU);
            }
            packed[3 * i + c] = static_cast<std::uint8_t>(
                (quantized_inverted_nibble(chs[c]) << 4) | (lo & 0x0FU));
        }
    }
    frags.emplace(0x0020, std::vector<std::uint8_t>(packed.begin(), packed.begin() + 8));
    frags.emplace(0x0028, std::vector<std::uint8_t>(packed.begin() + 8, packed.begin() + 16));
    frags.emplace(0x0030, std::vector<std::uint8_t>(packed.begin() + 16, packed.end()));

    BlockMap merged = merge_blocks(frags, live);
    BlockMap writes;
    for (const auto& [addr, data] : merged) {
        auto it = live.find(addr);
        if (it == live.end() || it->second != data) {
            writes[addr] = data;
        }
    }
    return writes;
}

BlockMap build_dpi_writes(const Profile& profile, const BlockMap& live) {
    MemoryFragments frags = encode_dpi_values_fragment(profile);
    for (auto& [addr, bytes] : encode_dpi_state_fragment(profile)) {
        frags.emplace(addr, std::move(bytes));
    }
    for (auto& [addr, bytes] : encode_stage_colors_fragment(profile)) {
        frags.emplace(addr, std::move(bytes));
    }
    BlockMap merged = merge_blocks(frags, live);
    BlockMap writes;
    for (const auto& [addr, data] : merged) {
        auto it = live.find(addr);
        if (it == live.end() || it->second != data) {
            writes[addr] = data;
        }
    }
    return writes;
}

}  // namespace

std::vector<std::uint16_t> block_starts(const MemoryFragments& fragments) {
    std::set<std::uint16_t> starts;
    for (const auto& [address, data] : fragments) {
        if (data.empty()) continue;
        std::uint16_t first = static_cast<std::uint16_t>((address / kMemoryBlockSize) * kMemoryBlockSize);
        std::uint16_t last = static_cast<std::uint16_t>(
            ((address + data.size() - 1) / kMemoryBlockSize) * kMemoryBlockSize);
        for (std::uint16_t blk = first; blk <= last; blk = static_cast<std::uint16_t>(blk + kMemoryBlockSize)) {
            starts.insert(blk);
        }
    }
    return std::vector<std::uint16_t>(starts.begin(), starts.end());
}

BlockMap merge_blocks(const MemoryFragments& fragments, const BlockMap& originals) {
    BlockMap merged = originals;
    for (const auto& [address, data] : fragments) {
        for (std::size_t offset = 0; offset < data.size(); ++offset) {
            std::uint16_t absolute = static_cast<std::uint16_t>(address + offset);
            std::uint16_t block = static_cast<std::uint16_t>((absolute / kMemoryBlockSize) * kMemoryBlockSize);
            std::uint8_t& dst = merged[block].at(absolute - block);
            if (absolute == 0x0033) {
                std::uint8_t low7 = static_cast<std::uint8_t>(dst & 0x7FU);
                std::uint8_t base = (low7 != 0) ? low7 : 0x3FU;
                dst = static_cast<std::uint8_t>(base | (data[offset] & 0x80U));
            } else if (absolute == 0x003A) {
                std::uint8_t low4 = static_cast<std::uint8_t>(dst & 0x0FU);
                std::uint8_t base = (low4 != 0) ? static_cast<std::uint8_t>(dst & 0x8FU) : 0x0BU;
                dst = static_cast<std::uint8_t>(base | (data[offset] & 0x70U));
            } else {
                dst = data[offset];
            }
        }
    }
    return merged;
}

std::vector<std::uint16_t> profile_block_addresses(const Profile& profile) {
    return block_starts(encode_profile_memory(profile));
}

WritePlan plan_memory_writes(
    const Profile& profile,
    const BlockMap& live_blocks,
    const std::vector<std::string>& force_domains) {
    MemoryFragments fragments = encode_profile_memory(profile);
    auto starts = block_starts(fragments);
    std::vector<std::uint16_t> missing;
    for (auto addr : starts) {
        if (live_blocks.find(addr) == live_blocks.end()) {
            missing.push_back(addr);
        }
    }
    if (!missing.empty()) {
        std::ostringstream oss;
        oss << "Missing live controller reads for block(s) ";
        for (std::size_t i = 0; i < missing.size(); ++i) {
            if (i > 0) oss << ", ";
            char buf[16];
            std::snprintf(buf, sizeof(buf), "0x%04x", missing[i]);
            oss << buf;
        }
        throw DeviceError(oss.str());
    }

    std::map<std::uint16_t, std::set<std::string>> block_domains;
    for (const auto& [addr, _] : fragments) {
        std::uint16_t block = static_cast<std::uint16_t>((addr / kMemoryBlockSize) * kMemoryBlockSize);
        auto dom = fragment_domain(addr);
        if (!dom.empty()) {
            block_domains[block].insert(std::string(dom));
        }
    }

    BlockMap merged = merge_blocks(fragments, live_blocks);
    std::set<std::string> forced(force_domains.begin(), force_domains.end());

    WritePlan plan;
    plan.considered_domains = all_considered_domains();
    std::set<std::string> changed;

    for (const auto& [frag_addr, data] : fragments) {
        auto dom = fragment_domain(frag_addr);
        if (dom.empty()) continue;
        std::string dom_s(dom);
        bool byte_differs = (forced.count(dom_s) > 0);
        if (!byte_differs) {
            for (std::size_t off = 0; off < data.size(); ++off) {
                std::uint16_t abs = static_cast<std::uint16_t>(frag_addr + off);
                std::uint16_t blk = static_cast<std::uint16_t>((abs / kMemoryBlockSize) * kMemoryBlockSize);
                if (merged.at(blk).at(abs - blk) != live_blocks.at(blk).at(abs - blk)) {
                    byte_differs = true;
                    break;
                }
            }
        }
        if (byte_differs) {
            changed.insert(std::move(dom_s));
        }
    }

    for (auto addr : starts) {
        const auto& doms = block_domains[addr];
        bool is_forced = std::any_of(doms.begin(), doms.end(), [&](const std::string& d) {
            return forced.count(d) > 0;
        });
        if (merged[addr] != live_blocks.at(addr) || is_forced) {
            plan.writes[addr] = merged[addr];
        } else {
            plan.unchanged_blocks.push_back(addr);
        }
    }
    plan.changed_domains.assign(changed.begin(), changed.end());
    std::sort(plan.changed_domains.begin(), plan.changed_domains.end());
    std::sort(plan.considered_domains.begin(), plan.considered_domains.end());
    return plan;
}

OwnedState decode_owned_state(const BlockMap& blocks) {
    OwnedState state;

    if (auto it = blocks.find(0x0008); it != blocks.end()) {
        const auto& buf = it->second;
        for (std::size_t reg = 0; reg < kButtonCount; ++reg) {
            if (reg < buf.size()) {
                std::size_t ui_idx = kButtonRegisterOrder[reg];
                state.button_codes[ui_idx] = buf[reg];
                state.button_bindings[ui_idx] = lookup_binding_for_code(buf[reg]);
            }
        }
    }

    if (auto it = blocks.find(0x0010); it != blocks.end() && it->second.size() >= 8) {
        const auto& b = it->second;
        const std::uint8_t high_bits = b[3];
        std::array<std::uint8_t, 6> nibbles = {{
            static_cast<std::uint8_t>(b[5] >> 4),
            static_cast<std::uint8_t>(b[5] & 0x0F),
            static_cast<std::uint8_t>(b[6] >> 4),
            static_cast<std::uint8_t>(b[6] & 0x0F),
            static_cast<std::uint8_t>(b[7] >> 4),
            static_cast<std::uint8_t>(b[7] & 0x0F),
        }};
        for (std::size_t i = 0; i < 6; ++i) {
            std::uint8_t code5 = static_cast<std::uint8_t>(
                nibbles[i] | (((high_bits >> i) & 1U) ? 0x10U : 0x00U));
            state.dpi_codes[i] = code5;
            state.dpi_values[i] = scale_code_to_dpi_5bit(code5);
            state.dpi_ambiguous[i] = false;
        }
    }

    if (auto it = blocks.find(0x0018); it != blocks.end() && it->second.size() >= 7) {
        const auto& b = it->second;
        state.enabled_mask = b[1];
        if (b[0] >= 0x18 && b[0] <= 0x1D) {
            state.active_stage = static_cast<int>(b[0] - 0x18);
        }
        state.double_click_ms = static_cast<int>(
            static_cast<std::uint16_t>(b[2]) |
            (static_cast<std::uint16_t>(b[3]) << 8));
        state.polling_rate = polling_rate_from_divisor(b[6]);
    }

    auto it18 = blocks.find(0x0018);
    auto it20 = blocks.find(0x0020);
    auto it28 = blocks.find(0x0028);
    auto it30 = blocks.find(0x0030);
    auto it38 = blocks.find(0x0038);

    if (it20 != blocks.end() && it28 != blocks.end() && it30 != blocks.end() &&
        it20->second.size() >= 8 && it28->second.size() >= 8 && it30->second.size() >= 2) {
        std::array<std::uint8_t, 18> raw{};
        std::copy_n(it20->second.begin(), 8, raw.begin());
        std::copy_n(it28->second.begin(), 8, raw.begin() + 8);
        std::copy_n(it30->second.begin(), 2, raw.begin() + 16);
        for (std::size_t stage = 0; stage < kDpiStageCount; ++stage) {
            state.stage_colors[stage] = decode_inverted_rgb(
                static_cast<int>(raw[3 * stage + 0] & 0x0FU),
                static_cast<int>(raw[3 * stage + 1] & 0x0FU),
                static_cast<int>(raw[3 * stage + 2] & 0x0FU));
            state.lighting_user_colors[stage] = decode_inverted_rgb(
                static_cast<int>((raw[3 * stage + 0] >> 4) & 0x0FU),
                static_cast<int>((raw[3 * stage + 1] >> 4) & 0x0FU),
                static_cast<int>((raw[3 * stage + 2] >> 4) & 0x0FU));
        }
    }

    if (it18 != blocks.end() && it18->second.size() >= 6) {
        const std::uint8_t b1c = it18->second[4];
        const std::uint8_t b1d = it18->second[5];
        const int spd = static_cast<int>(b1c & 0x07U);
        const bool ext = (it30 != blocks.end() && it30->second.size() >= 4 &&
                          (it30->second[3] & 0x80U) != 0);
        if ((b1d & 0x7FU) != 0) {
            state.lighting_user_color_mask = static_cast<std::uint8_t>(b1d & 0x7FU);
        }
        if (spd == 7) {
            state.lighting_mode = LightingMode::Off;
        } else if (b1c >= 0x80U) {
            if (spd <= 5) state.lighting_speed = spd;
            const std::uint8_t hi = static_cast<std::uint8_t>(b1c & 0xF0U);
            if (!ext && (b1c & 0xF8U) == 0x98U) {
                state.lighting_mode = LightingMode::Reactive;
            } else if (ext) {
                if (hi == 0x80U) state.lighting_mode = LightingMode::Flicker;
                else if (hi == 0x90U) state.lighting_mode = LightingMode::StarTrek;
                else if (hi == 0xA0U) state.lighting_mode = LightingMode::Ripple;
                else if (hi == 0xB0U) state.lighting_mode = LightingMode::Enraptured;
            } else {
                if (hi == 0x80U) state.lighting_mode = LightingMode::DpiBreathing;
                else if (hi == 0x90U) state.lighting_mode = LightingMode::CycleBreathing;
                else if (hi == 0xA0U) state.lighting_mode = LightingMode::DpiStatic;
                else if (hi == 0xB0U) state.lighting_mode = LightingMode::FlowingWater;
                else if (hi == 0xC0U) state.lighting_mode = LightingMode::MonoWater;
                else if (hi == 0xD0U) state.lighting_mode = LightingMode::Comet;
                else if (hi == 0xE0U) state.lighting_mode = LightingMode::Neon;
                else if (hi == 0xF0U) state.lighting_mode = LightingMode::Ambilight;
            }
        }
    }

    if (it38 != blocks.end() && it38->second.size() >= 8) {
        const auto& b38 = it38->second;
        if (b38[2] != 0 || b38[6] != 0 || b38[7] != 0) {
            state.lighting_direction = static_cast<int>((b38[2] >> 4) & 0x03U);
            state.lighting_symmetry = (b38[2] & 0x40U) != 0;
            state.lighting_brightness = 7 - static_cast<int>((b38[7] >> 4) & 0x07U);
            state.lighting_user_colors[6] = decode_inverted_rgb(
                static_cast<int>((b38[6] >> 4) & 0x0FU),
                static_cast<int>(b38[6] & 0x0FU),
                static_cast<int>(b38[7] & 0x0FU));
        }
    }
    return state;
}

std::vector<std::string> describe_divergence(const OwnedState& state, const Profile& profile) {
    std::vector<std::string> lines;

    try {
        auto frag = encode_buttons_fragment(profile);
        const auto& desired_regs = frag.at(0x0008);
        std::array<std::optional<std::uint8_t>, 5> desired_ui{};
        for (std::size_t reg = 0; reg < kButtonCount; ++reg) {
            std::size_t ui_idx = kButtonRegisterOrder[reg];
            if (ui_idx < 5 && reg < desired_regs.size()) {
                desired_ui[ui_idx] = desired_regs[reg];
            }
        }
        bool differs = false;
        std::vector<std::string> differing_names;
        static constexpr std::array<const char*, 5> names = {
            "left", "right", "middle", "back", "forward"};
        for (std::size_t i = 0; i < 5; ++i) {
            if (desired_ui[i] != state.button_codes[i]) {
                differs = true;
                differing_names.emplace_back(names[i]);
            }
        }
        if (differs) {
            std::string joined;
            for (std::size_t i = 0; i < differing_names.size(); ++i) {
                if (i > 0) joined += ", ";
                joined += differing_names[i];
            }
            lines.push_back("button assignments: " + joined);
        }
    } catch (...) {
    }

    try {
        auto desired_bytes = encode_dpi_values(profile);
        std::uint8_t high_mask = encode_dpi_high_bits(profile);
        std::array<std::uint8_t, 6> desired_codes = {{
            static_cast<std::uint8_t>((desired_bytes[0] >> 4) | (((high_mask >> 0) & 1U) ? 0x10U : 0U)),
            static_cast<std::uint8_t>((desired_bytes[0] & 0x0F) | (((high_mask >> 1) & 1U) ? 0x10U : 0U)),
            static_cast<std::uint8_t>((desired_bytes[1] >> 4) | (((high_mask >> 2) & 1U) ? 0x10U : 0U)),
            static_cast<std::uint8_t>((desired_bytes[1] & 0x0F) | (((high_mask >> 3) & 1U) ? 0x10U : 0U)),
            static_cast<std::uint8_t>((desired_bytes[2] >> 4) | (((high_mask >> 4) & 1U) ? 0x10U : 0U)),
            static_cast<std::uint8_t>((desired_bytes[2] & 0x0F) | (((high_mask >> 5) & 1U) ? 0x10U : 0U)),
        }};
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            if (state.dpi_codes[i].has_value() && *state.dpi_codes[i] != desired_codes[i]) {
                auto hw_val = scale_code_to_dpi_5bit(*state.dpi_codes[i]);
                std::string hw_text;
                if (hw_val.has_value()) {
                    hw_text = std::to_string(*hw_val);
                } else {
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), "code 0x%x", *state.dpi_codes[i]);
                    hw_text = buf;
                }
                lines.push_back("DPI stage " + std::to_string(i + 1) + ": hardware " +
                                hw_text + ", profile " + std::to_string(profile.dpi_stages[i].value));
            }
        }
    } catch (...) {
    }

    if (state.active_stage.has_value() && *state.active_stage != profile.active_dpi_stage) {
        lines.push_back("active DPI stage: hardware " + std::to_string(*state.active_stage + 1) +
                        ", profile " + std::to_string(profile.active_dpi_stage + 1));
    }

    if (state.enabled_mask.has_value()) {
        std::uint8_t desired_mask = 0;
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            if (profile.dpi_stages[i].enabled) {
                desired_mask |= static_cast<std::uint8_t>(1U << i);
            }
        }
        if (*state.enabled_mask != desired_mask) {
            char buf[64];
            std::snprintf(buf, sizeof(buf),
                          "DPI enable mask: hardware 0x%02x, profile 0x%02x",
                          *state.enabled_mask, desired_mask);
            lines.emplace_back(buf);
        }
    }

    if (state.double_click_ms.has_value() && *state.double_click_ms != profile.double_click_ms) {
        lines.push_back("double-click interval: hardware " +
                        std::to_string(*state.double_click_ms) + " ms");
    }

    if (state.polling_rate.has_value() && *state.polling_rate != profile.polling_rate) {
        lines.push_back("polling rate: hardware " +
                        std::to_string(*state.polling_rate) + " Hz");
    }

    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        std::string canonical = normalize_hex_color(profile.dpi_stages[i].color)
                                    .value_or(profile.dpi_stages[i].color);
        if (state.stage_colors[i].has_value() &&
            !same_hw_color_4bit(*state.stage_colors[i], canonical)) {
            lines.push_back("stage " + std::to_string(i + 1) + " color: hardware " +
                            *state.stage_colors[i] + ", profile " + profile.dpi_stages[i].color);
        }
    }

    if (state.lighting_mode.has_value() &&
        !same_hw_lighting_mode(*state.lighting_mode, profile.lighting.mode)) {
        lines.push_back("lighting mode: hardware " +
                        std::string(lighting_label(*state.lighting_mode)) + ", profile " +
                        std::string(lighting_label(profile.lighting.mode)));
    }
    if (profile.lighting.mode != LightingMode::Off) {
        if (state.lighting_brightness.has_value() &&
            *state.lighting_brightness != profile.lighting.brightness) {
            lines.push_back("lighting brightness: hardware " +
                            std::to_string(*state.lighting_brightness) + ", profile " +
                            std::to_string(profile.lighting.brightness));
        }
        if (state.lighting_speed.has_value() && *state.lighting_speed != profile.lighting.speed) {
            lines.push_back("lighting speed: hardware " +
                            std::to_string(*state.lighting_speed) + ", profile " +
                            std::to_string(profile.lighting.speed));
        }
    }
    if (state.lighting_direction.has_value() &&
        *state.lighting_direction != profile.lighting.direction) {
        lines.push_back("lighting direction: hardware " +
                        std::to_string(*state.lighting_direction) + ", profile " +
                        std::to_string(profile.lighting.direction));
    }
    if (state.lighting_symmetry.has_value() &&
        *state.lighting_symmetry != profile.lighting.symmetry) {
        lines.push_back("lighting symmetry: hardware " +
                        std::string(*state.lighting_symmetry ? "on" : "off"));
    }

    const auto desired_user = effective_user_colors(profile.lighting);
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        if (state.lighting_user_colors[i].has_value() &&
            !same_hw_color_4bit(*state.lighting_user_colors[i], desired_user[i])) {
            lines.push_back("palette slot " + std::to_string(i + 1) + ": hardware " +
                            *state.lighting_user_colors[i] + ", profile " + desired_user[i]);
        }
    }
    const std::uint8_t desired_mask = desired_user_mask_for(profile.lighting);
    if (state.lighting_user_color_mask.has_value() &&
        *state.lighting_user_color_mask != desired_mask) {
        char buf[64];
        std::snprintf(buf, sizeof(buf),
                      "lighting palette mask: hardware 0x%02x, profile 0x%02x",
                      *state.lighting_user_color_mask, desired_mask);
        lines.emplace_back(buf);
    }

    return lines;
}

PullResult apply_state_to_profile(const OwnedState& state, Profile& profile) {
    PullResult res;
    auto record = [&](std::string field, std::string old_v, std::string new_v) {
        res.changes.emplace_back(std::move(field), std::move(old_v), std::move(new_v));
    };

    for (std::size_t i = 0; i < 5; ++i) {
        if (!state.button_bindings[i].has_value()) {
            if (state.button_codes[i].has_value()) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "0x%02x", *state.button_codes[i]);
                res.warnings.push_back("button " + std::to_string(i + 1) +
                                       ": unrecognized controller code " + std::string(buf) +
                                       "; kept current assignment");
            }
            continue;
        }
        const auto& b = *state.button_bindings[i];
        auto& current = profile.buttons[i];
        if (current.kind != b.kind || current.action != b.action) {
            record("button " + std::to_string(i + 1), current.label, b.label);
            current = b;
        }
    }

    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        if (!state.dpi_values[i].has_value()) {
            if (state.dpi_codes[i].has_value()) {
                res.warnings.push_back("DPI stage " + std::to_string(i + 1) +
                                       ": unreadable scale nibble; kept current value");
            }
            continue;
        }
        if (state.dpi_ambiguous[i]) {
            auto other = alternative_scale_value(*state.dpi_codes[i], *state.dpi_values[i]);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "0x%x", *state.dpi_codes[i]);
            res.warnings.push_back(
                "DPI stage " + std::to_string(i + 1) + ": scale code " + std::string(buf) +
                " could mean " + std::to_string(*state.dpi_values[i]) + " or " +
                (other ? std::to_string(*other) : "?") + " DPI; kept the current profile value");
            continue;
        }
        auto& stage = profile.dpi_stages[i];
        if (stage.value != *state.dpi_values[i]) {
            record("DPI stage " + std::to_string(i + 1) + " value",
                   std::to_string(stage.value), std::to_string(*state.dpi_values[i]));
            stage.value = *state.dpi_values[i];
        }
    }

    if (state.enabled_mask.has_value()) {
        for (std::size_t i = 0; i < kDpiStageCount; ++i) {
            bool enabled = (*state.enabled_mask & (1U << i)) != 0;
            if (profile.dpi_stages[i].enabled != enabled) {
                record("DPI stage " + std::to_string(i + 1) + " enabled",
                       profile.dpi_stages[i].enabled ? "true" : "false",
                       enabled ? "true" : "false");
                profile.dpi_stages[i].enabled = enabled;
            }
        }
    }

    if (state.active_stage.has_value() && profile.active_dpi_stage != *state.active_stage) {
        record("active DPI stage",
               std::to_string(profile.active_dpi_stage + 1),
               std::to_string(*state.active_stage + 1));
        profile.active_dpi_stage = *state.active_stage;
    }

    if (state.double_click_ms.has_value()) {
        if (*state.double_click_ms >= kDoubleClickMinMs &&
            *state.double_click_ms <= kDoubleClickMaxMs) {
            if (profile.double_click_ms != *state.double_click_ms) {
                record("double-click interval",
                       std::to_string(profile.double_click_ms),
                       std::to_string(*state.double_click_ms));
                profile.double_click_ms = *state.double_click_ms;
            }
        } else {
            res.warnings.push_back(
                "double-click interval " + std::to_string(*state.double_click_ms) +
                " ms is outside the supported 8–300 ms range; kept the current value");
        }
    }

    if (state.polling_rate.has_value() && profile.polling_rate != *state.polling_rate) {
        record("polling rate",
               std::to_string(profile.polling_rate),
               std::to_string(*state.polling_rate));
        profile.polling_rate = *state.polling_rate;
    }

    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        if (!state.stage_colors[i].has_value()) continue;
        std::string canonical = normalize_hex_color(profile.dpi_stages[i].color)
                                    .value_or(profile.dpi_stages[i].color);
        if (!same_hw_color_4bit(canonical, *state.stage_colors[i])) {
            record("stage " + std::to_string(i + 1) + " color",
                   profile.dpi_stages[i].color, *state.stage_colors[i]);
            profile.dpi_stages[i].color = *state.stage_colors[i];
        }
    }

    if (state.lighting_mode.has_value() &&
        !same_hw_lighting_mode(*state.lighting_mode, profile.lighting.mode)) {
        record("lighting mode", std::string(lighting_label(profile.lighting.mode)),
               std::string(lighting_label(*state.lighting_mode)));
        profile.lighting.mode = *state.lighting_mode;
    }
    if (state.lighting_brightness.has_value() && profile.lighting.mode != LightingMode::Off &&
        profile.lighting.brightness != *state.lighting_brightness) {
        record("lighting brightness", std::to_string(profile.lighting.brightness),
               std::to_string(*state.lighting_brightness));
        profile.lighting.brightness = *state.lighting_brightness;
    }
    if (state.lighting_speed.has_value() && profile.lighting.mode != LightingMode::Off &&
        profile.lighting.speed != *state.lighting_speed) {
        record("lighting speed", std::to_string(profile.lighting.speed),
               std::to_string(*state.lighting_speed));
        profile.lighting.speed = *state.lighting_speed;
    }
    if (state.lighting_direction.has_value() &&
        profile.lighting.direction != *state.lighting_direction) {
        record("lighting direction", std::to_string(profile.lighting.direction),
               std::to_string(*state.lighting_direction));
        profile.lighting.direction = *state.lighting_direction;
    }
    if (state.lighting_symmetry.has_value() &&
        profile.lighting.symmetry != *state.lighting_symmetry) {
        record("lighting symmetry", profile.lighting.symmetry ? "on" : "off",
               *state.lighting_symmetry ? "on" : "off");
        profile.lighting.symmetry = *state.lighting_symmetry;
    }
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        if (state.lighting_user_colors[i].has_value() &&
            !same_hw_color_4bit(profile.lighting.user_colors[i], *state.lighting_user_colors[i])) {
            record("palette slot " + std::to_string(i + 1), profile.lighting.user_colors[i],
                   *state.lighting_user_colors[i]);
            profile.lighting.user_colors[i] = *state.lighting_user_colors[i];
        }
    }
    if (state.lighting_user_color_mask.has_value() && *state.lighting_user_color_mask != 0 &&
        profile.lighting.user_color_mask != *state.lighting_user_color_mask) {
        char old_b[8], new_b[8];
        std::snprintf(old_b, sizeof(old_b), "0x%02x", profile.lighting.user_color_mask);
        std::snprintf(new_b, sizeof(new_b), "0x%02x", *state.lighting_user_color_mask);
        record("lighting palette mask", old_b, new_b);
        profile.lighting.user_color_mask = *state.lighting_user_color_mask;
    }

    return res;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                          [](char a, char b) {
                              return std::tolower(static_cast<unsigned char>(a)) ==
                                     std::tolower(static_cast<unsigned char>(b));
                          });
    return it != haystack.end();
}

SensorModel detect_sensor_model(const DeviceInfo& info) {
    if (contains_ci(info.name, "2.4G") ||
        contains_ci(info.name, "wireless") ||
        contains_ci(info.name, "s203") ||
        contains_ci(info.name, "dongle") ||
        contains_ci(info.name, "receiver") ||
        contains_ci(info.name, "bt") ||
        contains_ci(info.path, "bluetooth") ||
        (info.vendor_id == kUsbVendorId && is_wireless_product_id(info.product_id)) ||
        (info.vendor_id == kUsbVendorId && info.product_id != 0 &&
         !is_wired_product_id(info.product_id))) {
        return SensorModel::InstantS203Wireless;
    }
    return SensorModel::InstantA825Wired;
}

std::string_view sensor_display_name(SensorModel model) {
    switch (model) {
        case SensorModel::InstantS203Wireless:
            return "Wireless · Instant S203 (200–12,800 DPI)";
        case SensorModel::InstantA825Wired:
            return "Wired · Instant A825 (600–12,800 DPI)";
    }
    return "Wired · Instant A825 (600–12,800 DPI)";
}

std::vector<int> supported_dpi_for_sensor(SensorModel model) {
    int min_dpi = (model == SensorModel::InstantS203Wireless) ? kWirelessS203MinDpi : kWiredA825MinDpi;
    std::vector<int> out;
    out.reserve(kSupportedDpi.size());
    for (int d : kSupportedDpi) {
        if (d >= min_dpi) out.push_back(d);
    }
    return out;
}

std::vector<DeviceInfo> discover_devices(const std::filesystem::path& sys_class) {
    std::vector<DeviceInfo> devices;
    std::error_code ec;
    if (!std::filesystem::exists(sys_class, ec)) {
        return devices;
    }
    std::vector<std::filesystem::path> entries;
    for (const auto& entry : std::filesystem::directory_iterator(sys_class, ec)) {
        if (entry.path().filename().string().rfind("hidraw", 0) == 0) {
            entries.push_back(entry.path());
        }
    }
    std::sort(entries.begin(), entries.end());

    for (const auto& entry : entries) {
        std::filesystem::path dev_link = entry / "device";
        auto parent = usb_parent(dev_link);
        if (!parent.has_value()) continue;
        auto vendor_str = read_trimmed_text(*parent / "idVendor");
        auto product_str = read_trimmed_text(*parent / "idProduct");
        if (!vendor_str.has_value() || !product_str.has_value()) continue;

        unsigned long vid = 0;
        unsigned long pid = 0;
        try {
            vid = std::stoul(*vendor_str, nullptr, 16);
            pid = std::stoul(*product_str, nullptr, 16);
        } catch (...) {
            continue;
        }
        std::string name = read_trimmed_text(*parent / "product").value_or("EvoFox Phantom Air");
        if (vid != kUsbVendorId) continue;
        bool known_pid = (pid <= 0xFFFF && is_supported_product_id(static_cast<std::uint16_t>(pid)));
        bool known_name = contains_ci(name, "Gaming Mouse") || contains_ci(name, "Phantom") ||
                          contains_ci(name, "2.4G") || contains_ci(name, "Wireless") ||
                          contains_ci(name, "S203") || contains_ci(name, "A825");
        if (!known_pid && !known_name) continue;

        std::filesystem::path resolved_dev = std::filesystem::weakly_canonical(dev_link, ec);
        std::optional<int> iface;
        if (!ec) {
            if (auto iface_str = read_trimmed_text(resolved_dev.parent_path() / "bInterfaceNumber");
                iface_str.has_value()) {
                try {
                    iface = static_cast<int>(std::stoul(*iface_str, nullptr, 16));
                } catch (...) {
                }
            }
            if (auto desc = read_binary(resolved_dev / "report_descriptor");
                desc.has_value() && !desc->empty() && !contains_report_id_7(*desc)) {
                continue;
            }
        }

        auto serial = read_trimmed_text(*parent / "serial");
        if (serial.has_value() && serial->empty()) serial.reset();

        devices.push_back(DeviceInfo{
            "/dev/" + entry.filename().string(),
            std::move(name),
            static_cast<std::uint16_t>(vid),
            static_cast<std::uint16_t>(pid),
            iface,
            serial,
            false,
        });
    }
    return devices;
}

void HidrawDevice::set_feature(int fd, const Packet& packet) {
    if (packet[0] != kFeatureReportId) {
        throw DeviceError("Refusing malformed HID feature report");
    }
    Packet buf = packet;
    if (::ioctl(fd, HIDIOCSFEATURE(buf.size()), buf.data()) < 0) {
        int err = errno;
        if (err == EACCES || err == EPERM) {
            throw PermissionDenied("No permission to configure this hidraw device");
        }
        throw DeviceError(std::string("HID feature write failed: ") + std::strerror(err));
    }
}

Packet HidrawDevice::get_feature(int fd, std::uint8_t report_id, std::size_t length) {
    if (length != kFeatureReportLength) {
        throw DeviceError("Refusing malformed HID feature read");
    }
    Packet buf{};
    buf[0] = report_id;
    if (::ioctl(fd, HIDIOCGFEATURE(buf.size()), buf.data()) < 0) {
        int err = errno;
        if (err == EACCES || err == EPERM) {
            throw PermissionDenied("No permission to read this hidraw device");
        }
        throw DeviceError(std::string("HID feature read failed: ") + std::strerror(err));
    }
    return buf;
}

HidrawDevice::HidrawDevice(DeviceInfo info) : info_(std::move(info)) {
    fd_ = ::open(info_.path.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (fd_ < 0) {
        int err = errno;
        if (err == EACCES || err == EPERM) {
            throw PermissionDenied(
                "Cannot open " + info_.path +
                "; install the included udev rule and reconnect the mouse");
        }
        throw DeviceError("Cannot open " + info_.path + ": " + std::strerror(err));
    }
}

HidrawDevice::~HidrawDevice() {
    close();
}

void HidrawDevice::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void HidrawDevice::sleep_ms(int ms) const {
    if (ms > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

void HidrawDevice::raw_set_feature(const Packet& packet) {
    set_feature(fd_, packet);
}

Packet HidrawDevice::raw_get_feature(std::uint8_t report_id, std::size_t length) {
    return get_feature(fd_, report_id, length);
}

std::vector<Packet> HidrawDevice::commit_memory_blocks(const BlockMap& blocks, bool verify) {
    std::vector<Packet> packets;
    if (blocks.empty()) {
        return packets;
    }
    for (const auto& [addr, data] : blocks) {
        auto wr = write_memory(addr, data, /*verify=*/false);
        packets.insert(packets.end(), wr.begin(), wr.end());
    }
    auto finalize = encode_memory_finalize();
    for (const auto& frame : finalize) {
        raw_set_feature(frame);
        sleep_ms(16);
    }
    packets.insert(packets.end(), finalize.begin(), finalize.end());
    if (verify) {
        for (const auto& [addr, data] : blocks) {
            auto actual = read_memory(addr, data.size());
            if (actual != data) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "Persistent write verification failed at 0x%04x", addr);
                throw DeviceError(buf);
            }
        }
    }
    for (const auto& [addr, data] : blocks) {
        if (data.size() == kMemoryBlockSize && (addr % kMemoryBlockSize) == 0) {
            cached_blocks_[addr] = data;
        }
    }
    return packets;
}

std::vector<Packet> HidrawDevice::apply_lighting(const Profile& profile) {
    profile.validate();
    ScopedHidLock lock(info_, fd_);
    static constexpr std::array<std::uint16_t, 5> kLightBlocks = {
        0x0018, 0x0020, 0x0028, 0x0030, 0x0038,
    };
    std::vector<std::uint16_t> missing;
    for (auto addr : kLightBlocks) {
        if (cached_blocks_.find(addr) == cached_blocks_.end()) {
            missing.push_back(addr);
        }
    }
    if (!missing.empty()) {
        auto fetched = read_blocks_raw(missing, /*allow_zero_mask=*/true);
        for (const auto& [addr, data] : fetched) {
            cached_blocks_[addr] = data;
        }
    }

    auto build_with_recovery = [&](const BlockMap& base_snapshot) {
        BlockMap seed = base_snapshot;
        bool repair_18 = (seed.count(0x0018) > 0 && seed.at(0x0018).size() >= 2 &&
                          seed.at(0x0018)[1] == 0x00);
        if (repair_18) {
            seed = merge_blocks(encode_dpi_state_fragment(profile), seed);
        }
        bool repair_20 = (seed.count(0x0020) > 0 &&
                          std::all_of(seed.at(0x0020).begin(), seed.at(0x0020).end(),
                                      [](std::uint8_t b) { return b == 0; }));
        if (repair_20) {
            seed = merge_blocks(encode_stage_colors_fragment(profile), seed);
        }
        BlockMap w = build_lighting_writes(profile, seed);
        if (repair_18 && seed.count(0x0018) > 0 && seed.at(0x0018) != base_snapshot.at(0x0018)) {
            w[0x0018] = seed.at(0x0018);
            BlockMap lw = build_lighting_writes(profile, seed);
            if (lw.count(0x0018) > 0) w[0x0018] = lw.at(0x0018);
        }
        if (repair_20 && seed.count(0x0020) > 0 && seed.at(0x0020) != base_snapshot.at(0x0020)) {
            BlockMap lw = build_lighting_writes(profile, seed);
            w[0x0020] = lw.count(0x0020) > 0 ? lw.at(0x0020) : seed.at(0x0020);
        }
        return w;
    };

    BlockMap writes = build_with_recovery(cached_blocks_);
    if (writes.count(0x0018) > 0 && missing.empty()) {
        // Re-read 0x0018 fresh so hardware DPI stage changes made via mouse buttons are preserved.
        auto fresh18 = read_blocks_raw({0x0018}, /*allow_zero_mask=*/true);
        if (fresh18.at(0x0018).size() >= 2 && fresh18.at(0x0018)[1] != 0x00) {
            cached_blocks_[0x0018] = fresh18.at(0x0018);
            writes = build_with_recovery(cached_blocks_);
        }
    }

    std::vector<Packet> packets = commit_memory_blocks(writes, /*verify=*/true);

    // Sync live 0x07 0x14 color slots before 0x07 0x13 so SingleStatic/DPI modes and native presets
    // immediately update the controller's active LED state (including leaving Reactive mode).
    if (auto slots_colors = live_color_slots_for_mode(profile)) {
        auto slots = apply_color_slots_only(*slots_colors);
        packets.insert(packets.end(), slots.begin(), slots.end());
    }
    Packet live_light = encode_lighting(profile.lighting);
    raw_set_feature(live_light);
    sleep_ms(4);
    packets.push_back(live_light);
    return packets;
}

std::vector<Packet> HidrawDevice::send_button_response_event(
    const Profile& profile, std::size_t button_index, bool pressed) {
    if (profile.lighting.mode != LightingMode::Reactive ||
        button_index >= kButtonCount ||
        (profile.lighting.react_button_mask & (1U << button_index)) == 0) {
        return {};
    }
    ScopedHidLock lock(info_, fd_, /*non_blocking=*/true);
    if (!lock.locked()) {
        // Never delay evdev button delivery or interleave while an EEPROM transaction is in flight.
        return {};
    }
    Packet pkt = pressed
                     ? encode_button_response_flash(
                           profile.lighting.speed,
                           static_cast<std::uint8_t>(1U << (button_index % 6)))
                     : encode_button_response_restore(profile.lighting.speed);
    raw_set_feature(pkt);
    return {pkt};
}

std::vector<Packet> HidrawDevice::apply_color_slots_only(
    const std::array<std::string, kDpiStageCount>& colors) {
    ScopedHidLock lock(info_, fd_);
    std::vector<Packet> packets;
    packets.reserve(kDpiStageCount);
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        Packet p = encode_color(static_cast<int>(i), colors[i]);
        raw_set_feature(p);
        sleep_ms(2);
        packets.push_back(p);
    }
    sleep_ms(4);
    return packets;
}

Packet HidrawDevice::apply_color_slot_single(int slot, std::string_view color) {
    ScopedHidLock lock(info_, fd_);
    int safe_slot = std::clamp(slot, 0, static_cast<int>(kDpiStageCount) - 1);
    Packet p = encode_color(safe_slot, color);
    raw_set_feature(p);
    sleep_ms(2);
    return p;
}

std::vector<Packet> HidrawDevice::apply_active_stage_only(int stage) {
    if (stage < 0 || stage >= static_cast<int>(kDpiStageCount)) {
        throw ProtocolError("Invalid DPI stage index");
    }
    ScopedHidLock lock(info_, fd_);
    auto block = read_memory(0x0018, kMemoryBlockSize);
    if (block.size() >= 2 && block[1] == 0x00) {
        throw DeviceError("Controller returned zeroed DPI enable mask during live stage switch");
    }
    std::vector<Packet> packets;
    const std::uint8_t next_val = static_cast<std::uint8_t>(0x18 + stage);
    if (block[0] != next_val) {
        block[0] = next_val;
        packets = commit_memory_blocks({{0x0018, block}}, /*verify=*/true);
    } else {
        cached_blocks_[0x0018] = block;
        auto fin = encode_memory_finalize();
        for (const auto& frame : fin) {
            raw_set_feature(frame);
            sleep_ms(16);
        }
        packets.insert(packets.end(), fin.begin(), fin.end());
    }
    return packets;
}

std::vector<Packet> HidrawDevice::apply_dpi(const Profile& profile) {
    profile.validate();
    ScopedHidLock lock(info_, fd_);
    static constexpr std::array<std::uint16_t, 5> kDpiBlocks = {
        0x0010, 0x0018, 0x0020, 0x0028, 0x0030,
    };
    std::vector<std::uint16_t> missing;
    for (auto addr : kDpiBlocks) {
        if (cached_blocks_.find(addr) == cached_blocks_.end()) {
            missing.push_back(addr);
        }
    }
    if (!missing.empty()) {
        auto fetched = read_blocks_raw(missing, /*allow_zero_mask=*/true);
        for (const auto& [addr, data] : fetched) {
            cached_blocks_[addr] = data;
        }
    }
    BlockMap base = cached_blocks_;
    if (base.count(0x0018) > 0 && base.at(0x0018).size() >= 2 && base.at(0x0018)[1] == 0x00) {
        base = merge_blocks(encode_lighting_fragment(profile), base);
    }
    BlockMap writes = build_dpi_writes(profile, base);
    std::vector<Packet> packets;
    if (!writes.empty()) {
        packets = commit_memory_blocks(writes, /*verify=*/true);
    } else {
        auto fin = encode_memory_finalize();
        for (const auto& frame : fin) {
            raw_set_feature(frame);
            sleep_ms(16);
        }
        packets.insert(packets.end(), fin.begin(), fin.end());
    }
    if (auto slots_colors = live_color_slots_for_mode(profile)) {
        auto slots = apply_color_slots_only(*slots_colors);
        packets.insert(packets.end(), slots.begin(), slots.end());
    }
    if (!writes.empty() || live_color_slots_for_mode(profile).has_value()) {
        Packet live_light = encode_lighting(profile.lighting);
        raw_set_feature(live_light);
        sleep_ms(4);
        packets.push_back(live_light);
    }
    return packets;
}

std::optional<int> HidrawDevice::read_live_dpi_stage() {
    ScopedHidLock lock(info_, fd_);
    auto bytes = read_memory(0x0018, 1);
    if (!bytes.empty() && bytes[0] >= 0x18 && bytes[0] <= 0x1D) {
        return static_cast<int>(bytes[0] - 0x18);
    }
    return std::nullopt;
}

bool HidrawDevice::poll_input_activity() {
    if (fd_ < 0) return false;
    bool got = false;
    std::uint8_t buf[32]{};
    while (true) {
        ssize_t n = ::read(fd_, buf, sizeof(buf));
        if (n > 0) {
            got = true;
            continue;
        }
        break;
    }
    return got;
}

std::vector<std::uint8_t> HidrawDevice::read_memory(std::uint16_t address, std::size_t length) {
    ScopedHidLock lock(info_, fd_);
    auto tx = encode_memory_read_transaction(address, static_cast<int>(length));
    for (const auto& pkt : tx.prepare) {
        raw_set_feature(pkt);
        sleep_ms((pkt[1] == 0x18 && pkt[2] == 0x00) ? 4 : 2);
    }
    std::vector<std::uint8_t> result;
    result.reserve(length);
    try {
        for (const auto& pkt : tx.reads) {
            raw_set_feature(pkt);
            sleep_ms(2);
            Packet report = raw_get_feature(kFeatureReportId, kFeatureReportLength);
            result.push_back(report[1]);
        }
        sleep_ms(4);
        for (const auto& frame : tx.finish) {
            raw_set_feature(frame);
            sleep_ms(16);
        }
    } catch (...) {
        if (!tx.finish.empty()) {
            try {
                raw_set_feature(tx.finish.back());
                sleep_ms(16);
            } catch (...) {
            }
        }
        throw;
    }
    return result;
}

std::vector<Packet> HidrawDevice::write_memory(std::uint16_t address,
                                               const std::vector<std::uint8_t>& data,
                                               bool verify) {
    if (data.empty() || data.size() > 32 ||
        (address / 32) != ((address + data.size() - 1) / 32)) {
        throw DeviceError("Persistent writes must fit within one 32-byte controller page");
    }
    ScopedHidLock lock(info_, fd_);
    auto packets = encode_memory_write_transaction(address, data);
    for (const auto& pkt : packets) {
        if (pkt[1] == 0x18 && pkt[2] == 0x09) {
            sleep_ms(16);
        }
        raw_set_feature(pkt);
        if (pkt[1] == 0x18 && (pkt[2] == 0x09 || pkt[2] == 0x00)) {
            sleep_ms(16);
        } else {
            sleep_ms(2);
        }
    }
    if (verify) {
        auto actual = read_memory(address, data.size());
        if (actual != data) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Persistent write verification failed at 0x%04x", address);
            throw DeviceError(buf);
        }
    }
    if (data.size() == kMemoryBlockSize && (address % kMemoryBlockSize) == 0) {
        cached_blocks_[address] = data;
    }
    return packets;
}

std::vector<Packet> HidrawDevice::apply_live_reports(const Profile& profile) {
    profile.validate();
    ScopedHidLock lock(info_, fd_);
    Packet fire = encode_fire_interval(profile.fire_interval_ms);
    raw_set_feature(fire);
    sleep_ms(4);
    auto lighting = apply_lighting(profile);
    std::vector<Packet> out;
    out.reserve(1 + lighting.size());
    out.push_back(fire);
    out.insert(out.end(), lighting.begin(), lighting.end());
    return out;
}

BlockMap HidrawDevice::read_blocks_raw(const std::vector<std::uint16_t>& addresses,
                                       bool allow_zero_mask) {
    ScopedHidLock lock(info_, fd_);
    BlockMap blocks;
    for (auto addr : addresses) {
        blocks[addr] = read_memory(addr, kMemoryBlockSize);
    }
    if (!allow_zero_mask) {
        if (auto it = blocks.find(0x0018); it != blocks.end() && it->second.size() >= 2 &&
            it->second[1] == 0x00) {
            throw DeviceError(
                "Controller returned invalid data (DPI enable mask is zero). "
                "The mouse may still be initializing after a reconnect — "
                "wait a moment and try again.");
        }
    }
    for (const auto& [addr, data] : blocks) {
        cached_blocks_[addr] = data;
    }
    return blocks;
}

BlockMap HidrawDevice::read_blocks(const std::vector<std::uint16_t>& addresses) {
    return read_blocks_raw(addresses, /*allow_zero_mask=*/false);
}

AppliedResult HidrawDevice::apply_profile(const Profile& profile,
                                          const std::vector<std::string>& force_domains) {
    profile.validate();
    ScopedHidLock lock(info_, fd_);
    auto fragments = encode_profile_memory(profile);
    auto starts = block_starts(fragments);
    BlockMap live = read_blocks_raw(starts, /*allow_zero_mask=*/true);
    const bool zeroed_18 =
        (live.count(0x0018) > 0 && live.at(0x0018).size() >= 2 && live.at(0x0018)[1] == 0x00);
    if (!zeroed_18) {
        char usb_id[16];
        std::snprintf(usb_id, sizeof(usb_id), "%04x:%04x",
                      info_.vendor_id ? info_.vendor_id : kUsbVendorId,
                      info_.product_id ? info_.product_id : kUsbProductId);
        save_hardware_backup(live, std::nullopt, usb_id);
    }
    WritePlan plan = plan_memory_writes(profile, live, force_domains);
    std::vector<Packet> packets;

    try {
        packets = commit_memory_blocks(plan.writes, /*verify=*/true);
        Packet fire = encode_fire_interval(profile.fire_interval_ms);
        raw_set_feature(fire);
        sleep_ms(4);
        packets.push_back(fire);
        if (auto slots_colors = live_color_slots_for_mode(profile)) {
            auto slots = apply_color_slots_only(*slots_colors);
            packets.insert(packets.end(), slots.begin(), slots.end());
        }
        Packet live_light = encode_lighting(profile.lighting);
        raw_set_feature(live_light);
        sleep_ms(4);
        packets.push_back(live_light);
    } catch (...) {
        bool rolled_back = false;
        for (auto it = plan.writes.rbegin(); it != plan.writes.rend(); ++it) {
            if (zeroed_18 && it->first == 0x0018) continue;
            try {
                write_memory(it->first, live.at(it->first), /*verify=*/false);
                cached_blocks_[it->first] = live.at(it->first);
                rolled_back = true;
            } catch (const DeviceError&) {
            }
        }
        if (rolled_back) {
            try {
                for (const auto& frame : encode_memory_finalize()) {
                    raw_set_feature(frame);
                    sleep_ms(16);
                }
            } catch (const DeviceError&) {
            }
        }
        throw;
    }

    std::set<std::string> changed(plan.changed_domains.begin(), plan.changed_domains.end());
    std::vector<std::string> unchanged;
    for (const auto& dom : plan.considered_domains) {
        if (changed.count(dom) == 0) {
            unchanged.push_back(dom);
        }
    }
    return AppliedResult{std::move(packets), plan.changed_domains, std::move(unchanged)};
}

std::size_t HidrawDevice::replay_transactions(
    const std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>>& transactions,
    const std::vector<Packet>& trailing_direct) {
    ScopedHidLock lock(info_, fd_);
    std::size_t count = 0;
    for (const auto& [addr, data] : transactions) {
        write_memory(addr, data, /*verify=*/false);
        ++count;
    }
    bool has_finalize = false;
    for (const auto& pkt : trailing_direct) {
        if (pkt.size() >= 3 && pkt[0] == kFeatureReportId && pkt[1] == 0x18 && pkt[2] == 0x10) {
            has_finalize = true;
        }
        raw_set_feature(pkt);
        sleep_ms((pkt.size() >= 3 && pkt[1] == 0x18 && (pkt[2] == 0x10 || pkt[2] == 0x00)) ? 16 : 2);
    }
    if (!has_finalize) {
        auto finalize = encode_memory_finalize();
        for (const auto& pkt : finalize) {
            raw_set_feature(pkt);
            sleep_ms(16);
        }
    }
    for (const auto& [addr, data] : transactions) {
        if (read_memory(addr, data.size()) != data) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Baseline write verification failed at 0x%04x", addr);
            throw DeviceError(buf);
        }
    }
    return count;
}

SimulatorDevice::SimulatorDevice()
    : info_(DeviceInfo{
          "simulator://phantom-air",
          "Phantom Air · Simulator",
          kUsbVendorId,
          kUsbProductId,
          1,
          "SIMULATED",
          true,
      }) {}

std::vector<Packet> SimulatorDevice::apply_lighting(const Profile& profile) {
    profile.validate();
    if (!memory.count(0x0018) || memory[0x0018].size() < kMemoryBlockSize) {
        memory[0x0018] = {0x19, 0x3F, 0xC8, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
    static constexpr std::array<std::uint16_t, 5> kLightBlocks = {
        0x0018, 0x0020, 0x0028, 0x0030, 0x0038,
    };
    BlockMap live;
    for (auto addr : kLightBlocks) {
        auto it = memory.find(addr);
        live[addr] = (it != memory.end()) ? it->second : std::vector<std::uint8_t>(kMemoryBlockSize, 0);
    }
    BlockMap writes = build_lighting_writes(profile, live);
    std::vector<Packet> packets;
    for (const auto& [addr, data] : writes) {
        auto frames = encode_memory_write_transaction(addr, data);
        packets.insert(packets.end(), frames.begin(), frames.end());
        memory[addr] = data;
    }
    if (!writes.empty()) {
        auto fin = encode_memory_finalize();
        packets.insert(packets.end(), fin.begin(), fin.end());
    }
    if (auto slots_colors = live_color_slots_for_mode(profile)) {
        auto slots = apply_color_slots_only(*slots_colors);
        packets.insert(packets.end(), slots.begin(), slots.end());
    }
    packet_log.insert(packet_log.end(), packets.begin(), packets.end());
    return packets;
}

std::vector<Packet> SimulatorDevice::send_button_response_event(
    const Profile& profile, std::size_t button_index, bool pressed) {
    if (profile.lighting.mode != LightingMode::Reactive ||
        button_index >= kButtonCount ||
        (profile.lighting.react_button_mask & (1U << button_index)) == 0) {
        return {};
    }
    Packet pkt = pressed
                     ? encode_button_response_flash(
                           profile.lighting.speed,
                           static_cast<std::uint8_t>(1U << (button_index % 6)))
                     : encode_button_response_restore(profile.lighting.speed);
    packet_log.push_back(pkt);
    return {pkt};
}

std::vector<Packet> SimulatorDevice::apply_color_slots_only(
    const std::array<std::string, kDpiStageCount>& colors) {
    std::vector<Packet> packets;
    packets.reserve(kDpiStageCount);
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        packets.push_back(encode_color(static_cast<int>(i), colors[i]));
    }
    packet_log.insert(packet_log.end(), packets.begin(), packets.end());
    return packets;
}

Packet SimulatorDevice::apply_color_slot_single(int slot, std::string_view color) {
    int safe_slot = std::clamp(slot, 0, static_cast<int>(kDpiStageCount) - 1);
    Packet p = encode_color(safe_slot, color);
    packet_log.push_back(p);
    return p;
}

std::vector<Packet> SimulatorDevice::apply_active_stage_only(int stage) {
    if (stage < 0 || stage >= static_cast<int>(kDpiStageCount)) {
        throw ProtocolError("Invalid DPI stage index");
    }
    if (!memory.count(0x0018) || memory[0x0018].size() < kMemoryBlockSize) {
        memory[0x0018] = {0x19, 0x3F, 0xC8, 0x00, 0x93, 0xFF, 0x00, 0x00};
    }
    memory[0x0018][0] = static_cast<std::uint8_t>(0x18 + stage);
    auto frames = encode_memory_write_transaction(0x0018, memory[0x0018]);
    auto fin = encode_memory_finalize();
    frames.insert(frames.end(), fin.begin(), fin.end());
    packet_log.insert(packet_log.end(), frames.begin(), frames.end());
    return frames;
}

std::vector<Packet> SimulatorDevice::apply_dpi(const Profile& profile) {
    profile.validate();
    static constexpr std::array<std::uint16_t, 5> kDpiBlocks = {
        0x0010, 0x0018, 0x0020, 0x0028, 0x0030,
    };
    BlockMap live;
    for (auto addr : kDpiBlocks) {
        auto it = memory.find(addr);
        live[addr] = (it != memory.end()) ? it->second : std::vector<std::uint8_t>(kMemoryBlockSize, 0);
    }
    if (live[0x0018][1] == 0x00) {
        live[0x0018] = {0x19, 0x3F, 0xC8, 0x00, 0x93, 0xFF, 0x00, 0x00};
    }
    BlockMap writes = build_dpi_writes(profile, live);
    std::vector<Packet> packets;
    for (const auto& [addr, data] : writes) {
        auto frames = encode_memory_write_transaction(addr, data);
        packets.insert(packets.end(), frames.begin(), frames.end());
        memory[addr] = data;
    }
    auto fin = encode_memory_finalize();
    packets.insert(packets.end(), fin.begin(), fin.end());
    if (auto slots_colors = live_color_slots_for_mode(profile)) {
        auto slots = apply_color_slots_only(*slots_colors);
        packets.insert(packets.end(), slots.begin(), slots.end());
    }
    if (!writes.empty() || live_color_slots_for_mode(profile).has_value()) {
        packets.push_back(encode_lighting(profile.lighting));
    }
    packet_log.insert(packet_log.end(), packets.begin(), packets.end());
    return packets;
}

std::optional<int> SimulatorDevice::read_live_dpi_stage() {
    if (auto it = memory.find(0x0018); it != memory.end() && !it->second.empty() &&
        it->second[0] >= 0x18 && it->second[0] <= 0x1D) {
        return static_cast<int>(it->second[0] - 0x18);
    }
    return std::nullopt;
}

AppliedResult SimulatorDevice::apply_profile(const Profile& profile,
                                             const std::vector<std::string>& force_domains) {
    auto fragments = encode_profile_memory(profile);
    auto starts = block_starts(fragments);
    BlockMap live;
    for (auto addr : starts) {
        auto it = memory.find(addr);
        live[addr] = (it != memory.end()) ? it->second : std::vector<std::uint8_t>(kMemoryBlockSize, 0);
    }
    WritePlan plan = plan_memory_writes(profile, live, force_domains);
    std::vector<Packet> packets;
    for (const auto& [addr, data] : plan.writes) {
        auto frames = encode_memory_write_transaction(addr, data);
        packets.insert(packets.end(), frames.begin(), frames.end());
        memory[addr] = data;
    }
    if (!plan.writes.empty()) {
        auto finalize = encode_memory_finalize();
        packets.insert(packets.end(), finalize.begin(), finalize.end());
    }
    packets.push_back(encode_fire_interval(profile.fire_interval_ms));
    if (auto slots_colors = live_color_slots_for_mode(profile)) {
        auto slots = apply_color_slots_only(*slots_colors);
        packets.insert(packets.end(), slots.begin(), slots.end());
    }
    packets.push_back(encode_lighting(profile.lighting));
    packet_log.insert(packet_log.end(), packets.begin(), packets.end());

    std::set<std::string> changed(plan.changed_domains.begin(), plan.changed_domains.end());
    std::vector<std::string> unchanged;
    for (const auto& dom : plan.considered_domains) {
        if (changed.count(dom) == 0) {
            unchanged.push_back(dom);
        }
    }
    last_written_domains = plan.changed_domains;
    return AppliedResult{std::move(packets), plan.changed_domains, std::move(unchanged)};
}

std::vector<Packet> SimulatorDevice::apply_live_reports(const Profile& profile) {
    auto fire = encode_fire_interval(profile.fire_interval_ms);
    std::array<std::string, kDpiStageCount> colors{};
    for (std::size_t i = 0; i < kDpiStageCount; ++i) {
        colors[i] = profile.dpi_stages[i].color;
    }
    auto lighting = encode_lighting_transaction(profile.lighting, colors);
    std::vector<Packet> packets;
    packets.push_back(fire);
    packets.insert(packets.end(), lighting.begin(), lighting.end());
    packet_log.insert(packet_log.end(), packets.begin(), packets.end());
    return packets;
}

BlockMap SimulatorDevice::read_blocks(const std::vector<std::uint16_t>& addresses) {
    BlockMap out;
    for (auto addr : addresses) {
        auto it = memory.find(addr);
        out[addr] = (it != memory.end()) ? it->second : std::vector<std::uint8_t>(kMemoryBlockSize, 0);
    }
    return out;
}

std::string SimulatorDevice::diagnostics() const {
    std::ostringstream out;
    out << "Phantom Air simulator\nPackets sent:\n";
    for (const auto& pkt : packet_log) {
        out << format_packet(pkt) << '\n';
    }
    return out.str();
}

std::unique_ptr<DeviceBackend> connect(bool prefer_simulator) {
    if (!prefer_simulator) {
        auto devices = discover_devices();
        if (!devices.empty()) {
            return std::make_unique<HidrawDevice>(devices.front());
        }
    }
    return std::make_unique<SimulatorDevice>();
}

}  // namespace phantom_air
