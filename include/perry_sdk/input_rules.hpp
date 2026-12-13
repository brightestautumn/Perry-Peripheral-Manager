#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "perry_sdk/facets.hpp"
#include "perry_sdk/types.hpp"

namespace perry::sdk {

struct HostRuleSet {
    int schema_version = 1;
    std::vector<HostInputRule> rules;
    std::vector<MacroDef> macros;
};

/// Filter and validate host input rules.
/// Strictly rejects keyboard remap rules because OS-level keyboard remapping is handled by keyd.
std::vector<HostInputRule> sanitize_host_rules(const std::vector<HostInputRule>& rules,
                                               std::vector<std::string>* out_warnings = nullptr);

bool is_keyboard_remap_rule(const HostInputRule& rule);

nlohmann::json to_json(const HostRuleSet& set);
HostRuleSet host_rule_set_from_json(const nlohmann::json& j);

std::string default_host_rules_path();
void save_host_rules(const HostRuleSet& set, const std::string& path = "");
HostRuleSet load_host_rules(const std::string& path = "");

}  // namespace perry::sdk
