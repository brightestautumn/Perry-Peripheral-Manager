use crate::facets::DeviceInstance;
use crate::log::{log_info, log_warn};
use crate::module_host::{BrokeredLuauDevice, validate_luau_module_package};
use crate::storage::PerryStorage;
use crate::transport::{DiscoveredHidDevice, HidTransport};
use crate::types::{ModuleManifest, PerryError, Result, SDK_ABI_STRING, load_module_manifest_file};
use std::collections::HashSet;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone)]
pub struct InstalledModuleRecord {
    pub manifest: ModuleManifest,
    pub abi_error: String,
    pub loaded: bool,
}

fn sanitize_comment_line(s: &str) -> String {
    s.replace(['\r', '\n'], " ")
}

fn copy_dir_recursive(src: &Path, dst: &Path) -> Result<()> {
    std::fs::create_dir_all(dst)?;
    for entry in std::fs::read_dir(src)? {
        let entry = entry?;
        let ty = entry.file_type()?;
        if ty.is_symlink() {
            continue;
        }
        let target = dst.join(entry.file_name());
        if ty.is_dir() {
            copy_dir_recursive(&entry.path(), &target)?;
        } else {
            std::fs::copy(entry.path(), target)?;
        }
    }
    Ok(())
}

pub struct ModuleRegistry {
    search_paths: Vec<PathBuf>,
    modules: Vec<InstalledModuleRecord>,
}

impl Default for ModuleRegistry {
    fn default() -> Self {
        Self::new()
    }
}

impl ModuleRegistry {
    pub fn new() -> Self {
        Self {
            search_paths: vec![Self::user_modules_dir(), Self::system_modules_dir()],
            modules: Vec::new(),
        }
    }

    pub fn user_modules_dir() -> PathBuf {
        PerryStorage::default_data_dir().join("modules")
    }

    pub fn system_modules_dir() -> PathBuf {
        PathBuf::from("/usr/lib/perry/modules")
    }

    pub fn set_search_paths(&mut self, paths: Vec<PathBuf>) {
        self.search_paths = paths;
    }

    pub fn search_paths(&self) -> &[PathBuf] {
        &self.search_paths
    }

    pub fn modules(&self) -> &[InstalledModuleRecord] {
        &self.modules
    }

    pub fn find_module(&self, id_or_slug: &str) -> Option<&InstalledModuleRecord> {
        self.modules
            .iter()
            .find(|r| r.manifest.id == id_or_slug || r.manifest.slug == id_or_slug)
    }

    pub fn rescan(&mut self) {
        self.modules.clear();
        let mut seen = HashSet::new();
        let storage = PerryStorage::default();

        for root in &self.search_paths {
            if !root.is_dir() {
                continue;
            }
            let Ok(rd) = std::fs::read_dir(root) else {
                continue;
            };
            for entry in rd.flatten() {
                let p = entry.path();
                if !p.is_dir() {
                    continue;
                }
                let mf = p.join("manifest.json");
                if !mf.exists() {
                    continue;
                }
                match load_module_manifest_file(&mf) {
                    Ok(mut m) => {
                        if !seen.insert(m.id.clone()) {
                            continue;
                        }
                        m.enabled = storage.is_module_enabled(&m.id);
                        let abi_error = if m.is_abi_compatible() {
                            String::new()
                        } else {
                            let msg = format!(
                                "Incompatible sdk_abi '{}' (core expects {SDK_ABI_STRING})",
                                m.sdk_abi
                            );
                            log_warn("modules", &format!("{}: {msg}", m.id));
                            msg
                        };
                        log_info(
                            "modules",
                            &format!(
                                "Discovered module {} v{} [{}]",
                                m.id, m.version, m.category
                            ),
                        );
                        self.modules.push(InstalledModuleRecord {
                            manifest: m,
                            abi_error,
                            loaded: false,
                        });
                    }
                    Err(e) => {
                        log_warn(
                            "modules",
                            &format!("Skipped invalid manifest in {}: {e}", p.display()),
                        );
                    }
                }
            }
        }
        self.modules.sort_by(|a, b| a.manifest.name.cmp(&b.manifest.name));
    }

    pub fn set_module_enabled(&mut self, module_id: &str, enabled: bool) -> bool {
        let storage = PerryStorage::default();
        let _ = storage.set_module_enabled(module_id, enabled);
        for rec in &mut self.modules {
            if rec.manifest.id == module_id {
                rec.manifest.enabled = enabled;
                if !enabled {
                    rec.loaded = false;
                }
                log_info(
                    "modules",
                    &format!(
                        "{} module {module_id}",
                        if enabled { "Enabled" } else { "Disabled" }
                    ),
                );
                return true;
            }
        }
        false
    }

    pub fn install_from_local_dir(
        &mut self,
        source_dir: &Path,
        overwrite: bool,
        module_host_exe: Option<&Path>,
    ) -> Result<ModuleManifest> {
        let mf = source_dir.join("manifest.json");
        if !mf.exists() {
            return Err(PerryError::Manifest(
                "Selected folder does not contain a manifest.json file".into(),
            ));
        }
        let parsed = load_module_manifest_file(&mf)?;
        if !parsed.is_abi_compatible() {
            return Err(PerryError::Manifest(format!(
                "Module requires SDK ABI {}, incompatible with Perry {SDK_ABI_STRING}",
                parsed.sdk_abi
            )));
        }
        let script_src = parsed
            .resolved_entry_script_path()
            .ok_or_else(|| PerryError::Manifest("Invalid entry_script path".into()))?;
        if !script_src.exists() {
            return Err(PerryError::Manifest(format!(
                "Missing Luau module entry_script '{}' inside {}",
                parsed.entry_script,
                source_dir.display()
            )));
        }
        validate_luau_module_package(&parsed, module_host_exe)?;

        let target_root = self
            .search_paths
            .first()
            .cloned()
            .unwrap_or_else(Self::user_modules_dir);
        std::fs::create_dir_all(&target_root)?;
        let root_canon = target_root.canonicalize()?;
        let dst = root_canon.join(&parsed.slug);
        if !dst.starts_with(&root_canon) || dst == root_canon {
            return Err(PerryError::Manifest(format!(
                "Refusing to install module outside user modules directory: {}",
                parsed.slug
            )));
        }

        let same_dir = match (source_dir.canonicalize(), dst.canonicalize()) {
            (Ok(s), Ok(d)) => s == d,
            _ => false,
        };
        if !same_dir {
            if dst.exists() || dst.symlink_metadata().is_ok() {
                if !overwrite {
                    return Err(PerryError::Manifest(format!(
                        "Module '{}' is already installed at {}",
                        parsed.slug,
                        dst.display()
                    )));
                }
                let meta = dst.symlink_metadata()?;
                if meta.file_type().is_symlink() {
                    std::fs::remove_file(&dst)?;
                } else {
                    let dst_canon = dst.canonicalize()?;
                    if !dst_canon.starts_with(&root_canon) || dst_canon == root_canon {
                        return Err(PerryError::Manifest(
                            "Refusing to replace target outside user modules directory".into(),
                        ));
                    }
                    std::fs::remove_dir_all(&dst_canon)?;
                }
            }
            copy_dir_recursive(source_dir, &dst)?;
        }

        self.rescan();
        let mut installed = parsed;
        installed.install_dir = dst;
        Ok(installed)
    }

    pub fn uninstall_module(&mut self, id_or_slug: &str) -> Result<bool> {
        let user_dir = self
            .search_paths
            .first()
            .cloned()
            .unwrap_or_else(Self::user_modules_dir);
        let Some(rec) = self.find_module(id_or_slug) else {
            return Ok(false);
        };
        let target = rec.manifest.install_dir.clone();
        if !target.exists() && target.symlink_metadata().is_err() {
            return Ok(false);
        }
        // Fail closed: both canonical roots must resolve, target must sit strictly inside user_dir,
        // and carry a manifest.json ownership marker before recursive deletion.
        let user_canon = user_dir.canonicalize().map_err(|e| {
            PerryError::General(format!(
                "Refusing to uninstall module (cannot resolve user modules directory): {e}"
            ))
        })?;
        let target_canon = target.canonicalize().map_err(|e| {
            PerryError::General(format!(
                "Refusing to uninstall module (cannot resolve target path): {e}"
            ))
        })?;
        if !target_canon.starts_with(&user_canon) || target_canon == user_canon {
            return Err(PerryError::General(
                "Refusing to remove system module outside user modules directory".into(),
            ));
        }
        if target_canon.parent() != Some(user_canon.as_path())
            || !target_canon.join("manifest.json").is_file()
        {
            return Err(PerryError::General(
                "Refusing to remove directory without module ownership evidence".into(),
            ));
        }
        std::fs::remove_dir_all(&target_canon)?;
        self.rescan();
        Ok(true)
    }

    pub fn open_device_instance(
        &self,
        module_id: &str,
        transport: Box<dyn HidTransport>,
        module_host_exe: Option<&Path>,
    ) -> Result<Box<dyn DeviceInstance>> {
        let rec = self
            .find_module(module_id)
            .ok_or_else(|| PerryError::General(format!("Module not installed: {module_id}")))?;
        if !rec.abi_error.is_empty() {
            return Err(PerryError::Manifest(rec.abi_error.clone()));
        }
        let dev = BrokeredLuauDevice::open(rec.manifest.clone(), transport, module_host_exe)?;
        Ok(Box::new(dev))
    }

    pub fn find_matching_module_ids(&self, dev: &DiscoveredHidDevice) -> Vec<String> {
        self.modules
            .iter()
            .filter(|r| r.manifest.enabled && r.abi_error.is_empty() && dev.matches_any(&r.manifest.matches))
            .map(|r| r.manifest.id.clone())
            .collect()
    }

    pub fn generate_udev_rules(&self) -> String {
        let mut out = String::from(
            "# Generated by Perry — scoped non-root hidraw access for installed modules\n",
        );
        let mut seen = HashSet::new();
        for rec in &self.modules {
            out.push_str(&format!(
                "\n# {} ({})\n",
                sanitize_comment_line(&rec.manifest.name),
                sanitize_comment_line(&rec.manifest.id)
            ));
            for m in &rec.manifest.matches {
                if !seen.insert((m.vid, m.pid)) {
                    continue;
                }
                out.push_str(&format!(
                    "KERNEL==\"hidraw*\", ATTRS{{idVendor}}==\"{:04x}\", ATTRS{{idProduct}}==\"{:04x}\", MODE=\"0660\", TAG+=\"uaccess\"\n",
                    m.vid, m.pid
                ));
            }
        }
        out
    }
}
