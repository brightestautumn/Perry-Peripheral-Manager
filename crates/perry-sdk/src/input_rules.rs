use crate::facets::HostInputRule;
use crate::log::log_warn;
use crate::storage::PerryStorage;
use crate::types::{MacroDef, Result};
use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct HostRuleSet {
    pub schema_version: i32,
    pub rules: Vec<HostInputRule>,
    pub macros: Vec<MacroDef>,
}

impl Default for HostRuleSet {
    fn default() -> Self {
        Self {
            schema_version: 1,
            rules: Vec::new(),
            macros: Vec::new(),
        }
    }
}

pub fn is_keyboard_remap_rule(rule: &HostInputRule) -> bool {
    matches!(
        rule.source_input_kind.trim().to_ascii_lowercase().as_str(),
        "keyboard" | "keyboard_key" | "key" | "scancode"
    )
}

pub fn sanitize_host_rules(
    rules: &[HostInputRule],
    mut warnings: Option<&mut Vec<String>>,
) -> Vec<HostInputRule> {
    let mut clean = Vec::new();
    for r in rules {
        if is_keyboard_remap_rule(r) && (!r.allow_keyboard_remap || r.vid == 0 || r.pid == 0) {
            let msg = format!(
                "Rejected keyboard remap rule from module '{}' — OS keyboard remapping is handled externally by keyd unless explicitly opted in per external VID:PID.",
                r.module_id
            );
            log_warn("inputd-guard", &msg);
            if let Some(ws) = warnings.as_deref_mut() {
                ws.push(msg);
            }
            continue;
        }
        clean.push(r.clone());
    }
    clean
}

pub fn default_host_rules_path() -> PathBuf {
    PerryStorage::default_config_dir().join("host-rules.json")
}

pub fn save_host_rules(set: &HostRuleSet, path: Option<&Path>) -> Result<()> {
    let owned_default;
    let target = match path {
        Some(p) => p,
        None => {
            owned_default = default_host_rules_path();
            &owned_default
        }
    };
    let mut sanitized = set.clone();
    sanitized.rules = sanitize_host_rules(&set.rules, None);
    let val = serde_json::to_value(&sanitized)?;
    PerryStorage::atomic_write_json(target, &val)
}

pub fn load_host_rules(path: Option<&Path>) -> Result<HostRuleSet> {
    let owned_default;
    let target = match path {
        Some(p) => p,
        None => {
            owned_default = default_host_rules_path();
            &owned_default
        }
    };
    if !target.exists() {
        return Ok(HostRuleSet::default());
    }
    let text = std::fs::read_to_string(target)?;
    let mut set: HostRuleSet = serde_json::from_str(&text)?;
    set.rules = sanitize_host_rules(&set.rules, None);
    Ok(set)
}
