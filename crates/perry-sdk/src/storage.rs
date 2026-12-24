use crate::types::{
    AppPreferences, ColorPreset, DeviceCategory, MacroDef, PerryError, PerryProfile,
    ProfileStorageKind, Result, APP_VERSION,
};
use chrono::Local;
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::BTreeMap;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct AnchorPoint {
    pub x: f64,
    pub y: f64,
}

impl Default for AnchorPoint {
    fn default() -> Self {
        Self { x: 0.5, y: 0.5 }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct ModuleSavedData {
    pub schema_version: i32,
    pub module_id: String,
    pub active_profile_id: String,
    pub profiles: Vec<PerryProfile>,
    pub color_presets: Vec<ColorPreset>,
    pub custom_palettes: Vec<Vec<String>>,
    pub anchor_overrides: BTreeMap<String, AnchorPoint>,
}

impl Default for ModuleSavedData {
    fn default() -> Self {
        Self {
            schema_version: 1,
            module_id: String::new(),
            active_profile_id: String::new(),
            profiles: Vec::new(),
            color_presets: Vec::new(),
            custom_palettes: Vec::new(),
            anchor_overrides: BTreeMap::new(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct PerryBackupBundle {
    pub schema_version: i32,
    pub created_at: String,
    pub app_version: String,
    pub preferences: AppPreferences,
    pub macros: Vec<MacroDef>,
    pub modules: Vec<ModuleSavedData>,
}

impl Default for PerryBackupBundle {
    fn default() -> Self {
        Self {
            schema_version: 1,
            created_at: Local::now().format("%Y-%m-%dT%H:%M:%S").to_string(),
            app_version: APP_VERSION.into(),
            preferences: AppPreferences::default(),
            macros: Vec::new(),
            modules: Vec::new(),
        }
    }
}

fn sanitize_filename(input: &str) -> String {
    let out: String = input
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || matches!(c, '-' | '_' | '.') {
                c
            } else {
                '_'
            }
        })
        .collect();
    if out.is_empty() {
        "module".into()
    } else {
        out
    }
}

#[derive(Debug, Clone)]
pub struct PerryStorage {
    config_dir: PathBuf,
}

impl Default for PerryStorage {
    fn default() -> Self {
        Self::new(None)
    }
}

impl PerryStorage {
    pub fn default_config_dir() -> PathBuf {
        if let Ok(xdg) = std::env::var("XDG_CONFIG_HOME") {
            if !xdg.is_empty() {
                return PathBuf::from(xdg).join("perry");
            }
        }
        let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".into());
        PathBuf::from(home).join(".config").join("perry")
    }

    pub fn default_data_dir() -> PathBuf {
        if let Ok(xdg) = std::env::var("XDG_DATA_HOME") {
            if !xdg.is_empty() {
                return PathBuf::from(xdg).join("perry");
            }
        }
        let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".into());
        PathBuf::from(home).join(".local").join("share").join("perry")
    }

    pub fn new(config_root: Option<PathBuf>) -> Self {
        Self {
            config_dir: config_root.unwrap_or_else(Self::default_config_dir),
        }
    }

    pub fn config_dir(&self) -> &Path {
        &self.config_dir
    }

    pub fn atomic_write_json(path: &Path, val: &Value) -> Result<()> {
        static SEQ: AtomicU64 = AtomicU64::new(0);
        if let Some(parent) = path.parent() {
            if !parent.as_os_str().is_empty() {
                std::fs::create_dir_all(parent)?;
            }
        }
        let pid = std::process::id();
        let seq = SEQ.fetch_add(1, Ordering::Relaxed) + 1;
        let tmp_name = format!(
            "{}.tmp-{pid}-{seq}",
            path.file_name().and_then(|n| n.to_str()).unwrap_or("data")
        );
        let tmp = path.with_file_name(tmp_name);
        let serialized = serde_json::to_string_pretty(val)? + "\n";
        let write_res = (|| -> std::io::Result<()> {
            let mut f = std::fs::File::create(&tmp)?;
            f.write_all(serialized.as_bytes())?;
            f.flush()?;
            Ok(())
        })();
        if let Err(e) = write_res {
            let _ = std::fs::remove_file(&tmp);
            return Err(PerryError::Io(e));
        }
        std::fs::rename(&tmp, path)?;
        Ok(())
    }

    fn module_data_path(&self, module_id: &str) -> PathBuf {
        self.config_dir
            .join("modules")
            .join(format!("{}.json", sanitize_filename(module_id)))
    }

    fn enabled_state_path(&self) -> PathBuf {
        self.config_dir.join("modules_enabled.json")
    }

    pub fn load_preferences(&self) -> AppPreferences {
        let p = self.config_dir.join("preferences.json");
        let Ok(text) = std::fs::read_to_string(p) else {
            return AppPreferences::default();
        };
        let mut prefs: AppPreferences = serde_json::from_str(&text).unwrap_or_default();
        if prefs.catalog_url.trim()
            == "https://raw.githubusercontent.com/Perry-Linux/Perry-Modules/main/index.json"
        {
            prefs.catalog_url = crate::types::DEFAULT_CATALOG_URL.to_string();
        }
        prefs
    }

    pub fn save_preferences(&self, prefs: &AppPreferences) -> Result<()> {
        let val = serde_json::to_value(prefs)?;
        Self::atomic_write_json(&self.config_dir.join("preferences.json"), &val)
    }

    pub fn is_module_enabled(&self, module_id: &str) -> bool {
        let p = self.enabled_state_path();
        let Ok(text) = std::fs::read_to_string(p) else {
            return true;
        };
        let Ok(Value::Object(map)) = serde_json::from_str::<Value>(&text) else {
            return true;
        };
        map.get(module_id).and_then(Value::as_bool).unwrap_or(true)
    }

    pub fn set_module_enabled(&self, module_id: &str, enabled: bool) -> Result<()> {
        let p = self.enabled_state_path();
        let mut map: serde_json::Map<String, Value> = std::fs::read_to_string(&p)
            .ok()
            .and_then(|t| serde_json::from_str::<Value>(&t).ok())
            .and_then(|v| v.as_object().cloned())
            .unwrap_or_default();
        map.insert(module_id.to_string(), Value::Bool(enabled));
        Self::atomic_write_json(&p, &Value::Object(map))
    }

    pub fn load_module_data(
        &self,
        module_id: &str,
        default_category: DeviceCategory,
        default_state: &Value,
    ) -> ModuleSavedData {
        let p = self.module_data_path(module_id);
        let mut data = std::fs::read_to_string(&p)
            .ok()
            .and_then(|t| serde_json::from_str::<ModuleSavedData>(&t).ok())
            .unwrap_or_default();
        data.module_id = module_id.to_string();
        if data.profiles.is_empty() {
            let def_prof = PerryProfile {
                id: "default".into(),
                name: "Default".into(),
                module_id: module_id.to_string(),
                category: default_category,
                storage_kind: ProfileStorageKind::HostSide,
                onboard_slot: -1,
                module_state: default_state.clone(),
            };
            data.active_profile_id = def_prof.id.clone();
            data.profiles.push(def_prof);
        } else if !data.profiles.iter().any(|pr| pr.id == data.active_profile_id) {
            data.active_profile_id = data.profiles[0].id.clone();
        }
        data
    }

    pub fn save_module_data(&self, data: &ModuleSavedData) -> Result<()> {
        let val = serde_json::to_value(data)?;
        Self::atomic_write_json(&self.module_data_path(&data.module_id), &val)
    }

    pub fn load_macros(&self) -> Vec<MacroDef> {
        let p = self.config_dir.join("macros.json");
        let Ok(text) = std::fs::read_to_string(p) else {
            return Vec::new();
        };
        if let Ok(list) = serde_json::from_str::<Vec<MacroDef>>(&text) {
            return list;
        }
        serde_json::from_str::<Value>(&text)
            .ok()
            .and_then(|v| v.get("macros").cloned())
            .and_then(|m| serde_json::from_value(m).ok())
            .unwrap_or_default()
    }

    pub fn save_macros(&self, macros: &[MacroDef]) -> Result<()> {
        let val = serde_json::json!({
            "schema_version": 1,
            "macros": macros,
        });
        Self::atomic_write_json(&self.config_dir.join("macros.json"), &val)
    }

    pub fn export_profile_file(&self, profile: &PerryProfile, path: &Path) -> Result<()> {
        let val = serde_json::to_value(profile)?;
        Self::atomic_write_json(path, &val)
    }

    pub fn import_profile_file(&self, path: &Path) -> Result<PerryProfile> {
        let text = std::fs::read_to_string(path)?;
        Ok(serde_json::from_str(&text)?)
    }

    pub fn create_backup_bundle(&self) -> PerryBackupBundle {
        let mut bundle = PerryBackupBundle {
            preferences: self.load_preferences(),
            macros: self.load_macros(),
            ..Default::default()
        };
        let mods_dir = self.config_dir.join("modules");
        if let Ok(rd) = std::fs::read_dir(mods_dir) {
            for ent in rd.flatten() {
                let p = ent.path();
                if p.extension().and_then(|s| s.to_str()) != Some("json") {
                    continue;
                }
                if let Ok(text) = std::fs::read_to_string(&p) {
                    if let Ok(md) = serde_json::from_str::<ModuleSavedData>(&text) {
                        bundle.modules.push(md);
                    }
                }
            }
        }
        bundle.modules.sort_by(|a, b| a.module_id.cmp(&b.module_id));
        bundle
    }

    pub fn export_backup_file(&self, path: &Path) -> Result<()> {
        let val = serde_json::to_value(self.create_backup_bundle())?;
        Self::atomic_write_json(path, &val)
    }

    pub fn preview_backup_file(&self, path: &Path) -> Result<PerryBackupBundle> {
        let text = std::fs::read_to_string(path)?;
        Ok(serde_json::from_str(&text)?)
    }

    pub fn restore_backup_file(&self, path: &Path) -> Result<PerryBackupBundle> {
        let bundle = self.preview_backup_file(path)?;
        self.save_preferences(&bundle.preferences)?;
        self.save_macros(&bundle.macros)?;
        for m in &bundle.modules {
            if !m.module_id.is_empty() {
                self.save_module_data(m)?;
            }
        }
        Ok(bundle)
    }
}
