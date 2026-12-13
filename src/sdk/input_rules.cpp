#include "perry_sdk/input_rules.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

#include "perry_sdk/log.hpp"
#include "perry_sdk/storage.hpp"

namespace perry::sdk {

namespace fs = std::filesystem;

namespace {

std::string lower_copy(std::string_view sv) {
    std::string s;
    s.reserve(sv.size());
    for (char c : sv) s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return s;
}

}  // namespace

bool is_keyboard_remap_rule(const HostInputRule& rule) {
    std::string k = lower_copy(rule.source_input_kind);
    return k == "keyboard" || k == "keyboard_key" || k == "key" || k == "scancode";
}

std::vector<HostInputRule> sanitize_host_rules(const std::vector<HostInputRule>& rules,
                                               std::vector<std::string>* out_warnings) {
    std::vector<HostInputRule> clean;
    for (const auto& r : rules) {
        if (is_keyboard_remap_rule(r)) {
            std::string warn =
                "Rejected keyboard remap rule from module '" + r.module_id +
                "' — OS keyboard remapping is handled externally by keyd.";
            log_warn("inputd-guard", warn);
            if (out_warnings) out_warnings->push_back(warn);
            continue;
        }
        clean.push_back(r);
    }
    return clean;
}

nlohmann::json to_json(const HostRuleSet& set) {
    nlohmann::json r_arr = nlohmann::json::array();
    for (const auto& r : set.rules) {
        r_arr.push_back({
            {"module_id", r.module_id},
            {"vid", r.vid},
            {"pid", r.pid},
            {"source_input_kind", r.source_input_kind},
            {"source_code", r.source_code},
            {"target_kind", r.target_kind},
            {"target_action", r.target_action},
        });
    }
    nlohmann::json m_arr = nlohmann::json::array();
    for (const auto& m : set.macros) m_arr.push_back(to_json(m));
    return {
        {"schema_version", set.schema_version},
        {"rules", std::move(r_arr)},
        {"macros", std::move(m_arr)},
    };
}

HostRuleSet host_rule_set_from_json(const nlohmann::json& j) {
    HostRuleSet set;
    set.schema_version = j.value("schema_version", 1);
    if (j.contains("rules") && j.at("rules").is_array()) {
        for (const auto& rj : j.at("rules")) {
            HostInputRule r;
            r.module_id = rj.value("module_id", "");
            r.vid = static_cast<std::uint16_t>(rj.value("vid", 0));
            r.pid = static_cast<std::uint16_t>(rj.value("pid", 0));
            r.source_input_kind = rj.value("source_input_kind", "");
            r.source_code = rj.value("source_code", 0U);
            r.target_kind = rj.value("target_kind", "disabled");
            r.target_action = rj.value("target_action", "");
            if (!is_keyboard_remap_rule(r)) set.rules.push_back(std::move(r));
        }
    }
    if (j.contains("macros") && j.at("macros").is_array()) {
        for (const auto& mj : j.at("macros")) {
            set.macros.push_back(macro_def_from_json(mj));
        }
    }
    return set;
}

std::string default_host_rules_path() {
    return (fs::path(PerryStorage::default_config_dir()) / "host-rules.json").string();
}

void save_host_rules(const HostRuleSet& set, const std::string& path) {
    std::string target = path.empty() ? default_host_rules_path() : path;
    HostRuleSet sanitized = set;
    sanitized.rules = sanitize_host_rules(set.rules);
    fs::path p(target);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = target + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) throw PerryError("Cannot open host rules file: " + tmp.string());
        out << to_json(sanitized).dump(2) << '\n';
    }
    fs::rename(tmp, p);
}

HostRuleSet load_host_rules(const std::string& path) {
    std::string target = path.empty() ? default_host_rules_path() : path;
    if (!fs::exists(target)) return HostRuleSet{};
    std::ifstream in(target);
    if (!in) throw PerryError("Cannot read host rules file: " + target);
    nlohmann::json j;
    in >> j;
    return host_rule_set_from_json(j);
}

}  // namespace perry::sdk
