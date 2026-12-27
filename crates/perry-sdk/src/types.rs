use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::fmt;
use std::path::{Component, Path, PathBuf};
use thiserror::Error;

pub const APP_NAME: &str = "Perry";
pub const APP_VERSION: &str = "1.0.0";
pub const SDK_ABI_MAJOR: i32 = 1;
pub const SDK_ABI_MINOR: i32 = 0;
pub const SDK_ABI_STRING: &str = "1.0";
pub const GITHUB_CORE_URL: &str = "https://github.com/brightestautumn/Perry-Peripheral-Manager";
pub const GITHUB_MODULES_URL: &str = "https://github.com/brightestautumn/Perry-Modules";
pub const DEFAULT_CATALOG_URL: &str =
    "https://raw.githubusercontent.com/brightestautumn/Perry-Modules/main/catalogue.json";

#[derive(Debug, Error)]
pub enum PerryError {
    #[error("{0}")]
    General(String),
    #[error("Validation error: {0}")]
    Validation(String),
    #[error("Transport error: {0}")]
    Transport(String),
    #[error("Manifest error: {0}")]
    Manifest(String),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("JSON error: {0}")]
    Json(#[from] serde_json::Error),
}

pub type Result<T> = std::result::Result<T, PerryError>;

/// Canonical tab identifiers shared across every device of a given [`DeviceCategory`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum DeviceTabId {
    Controls,
    Audio,
    Display,
    Lighting,
    Performance,
    Macros,
    Device,
}

impl DeviceTabId {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Controls => "controls",
            Self::Audio => "audio",
            Self::Display => "display",
            Self::Lighting => "lighting",
            Self::Performance => "perf",
            Self::Macros => "macros",
            Self::Device => "device",
        }
    }

    pub fn parse_lossy(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "controls" => Some(Self::Controls),
            "audio" => Some(Self::Audio),
            "display" => Some(Self::Display),
            "lighting" => Some(Self::Lighting),
            "perf" | "performance" => Some(Self::Performance),
            "macros" => Some(Self::Macros),
            "device" => Some(Self::Device),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum DeviceCategory {
    Mouse,
    Keyboard,
    Speaker,
    Gamepad,
    Headset,
    Mic,
    Monitor,
    #[default]
    Other,
}

impl DeviceCategory {
    pub const ALL: [Self; 7] = [
        Self::Mouse,
        Self::Keyboard,
        Self::Speaker,
        Self::Gamepad,
        Self::Headset,
        Self::Mic,
        Self::Monitor,
    ];

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Mouse => "mouse",
            Self::Keyboard => "keyboard",
            Self::Speaker => "speaker",
            Self::Gamepad => "gamepad",
            Self::Headset => "headset",
            Self::Mic => "mic",
            Self::Monitor => "monitor",
            Self::Other => "other",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Mouse => "Mouse",
            Self::Keyboard => "Keyboard",
            Self::Speaker => "Speakers",
            Self::Gamepad => "Gamepad",
            Self::Headset => "Headset",
            Self::Mic => "Microphone",
            Self::Monitor => "Monitor",
            Self::Other => "Peripheral",
        }
    }

    /// Standardized workspace tab layout per device category (never ad-hoc per module).
    pub fn standard_tabs(self) -> &'static [DeviceTabId] {
        match self {
            Self::Mouse | Self::Keyboard | Self::Gamepad => &[
                DeviceTabId::Controls,
                DeviceTabId::Lighting,
                DeviceTabId::Performance,
                DeviceTabId::Macros,
                DeviceTabId::Device,
            ],
            Self::Headset | Self::Speaker | Self::Mic => &[
                DeviceTabId::Audio,
                DeviceTabId::Lighting,
                DeviceTabId::Device,
            ],
            Self::Monitor => &[
                DeviceTabId::Display,
                DeviceTabId::Lighting,
                DeviceTabId::Device,
            ],
            Self::Other => &[
                DeviceTabId::Controls,
                DeviceTabId::Lighting,
                DeviceTabId::Performance,
                DeviceTabId::Device,
            ],
        }
    }

    pub fn parse_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "mouse" | "mice" => Self::Mouse,
            "keyboard" | "keyboards" => Self::Keyboard,
            "speaker" | "speakers" => Self::Speaker,
            "gamepad" | "controller" | "gamepads" => Self::Gamepad,
            "headset" | "headsets" | "headphones" | "audio" => Self::Headset,
            "mic" | "microphone" | "mics" => Self::Mic,
            "monitor" | "display" | "monitors" => Self::Monitor,
            _ => Self::Other,
        }
    }
}

/// Validates a user-configured module catalog URL (HTTPS only, blocks loopback/private/link-local literals).
pub fn validate_catalog_url(raw: &str) -> std::result::Result<String, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("Catalog URL is empty.".into());
    }
    let Some(rest) = trimmed.strip_prefix("https://") else {
        return Err("Catalog URL must start with https://".into());
    };
    let authority = rest.split('/').next().unwrap_or("");
    if authority.is_empty() {
        return Err("Catalog URL is missing a host.".into());
    }
    if authority.contains('@') {
        return Err("Catalog URL must not contain credentials.".into());
    }
    let host_raw = if let Some(after_bracket) = authority.strip_prefix('[') {
        after_bracket.split(']').next().unwrap_or("")
    } else {
        authority.split(':').next().unwrap_or("")
    };
    let host = host_raw.trim_end_matches('.').to_ascii_lowercase();
    if host.is_empty() || host == "localhost" || host.ends_with(".localhost") || host.ends_with(".local") {
        return Err("Catalog URL host must be a public HTTPS endpoint.".into());
    }
    if let Ok(ip) = host.parse::<std::net::IpAddr>() {
        let disallowed = match ip {
            std::net::IpAddr::V4(v4) => {
                v4.is_loopback()
                    || v4.is_private()
                    || v4.is_link_local()
                    || v4.is_unspecified()
                    || v4.is_broadcast()
                    || v4.is_multicast()
            }
            std::net::IpAddr::V6(v6) => {
                v6.is_loopback()
                    || v6.is_unspecified()
                    || v6.is_unique_local()
                    || v6.is_unicast_link_local()
                    || v6.is_multicast()
            }
        };
        if disallowed {
            return Err("Catalog URL must not target private or loopback IP addresses.".into());
        }
    }
    Ok(trimmed.to_string())
}

impl fmt::Display for DeviceCategory {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.as_str())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ConnectionStatus {
    #[default]
    Disconnected,
    Connecting,
    Wired,
    Wireless,
    Simulated,
    Error,
}

impl ConnectionStatus {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Disconnected => "disconnected",
            Self::Connecting => "connecting",
            Self::Wired => "wired",
            Self::Wireless => "wireless",
            Self::Simulated => "simulated",
            Self::Error => "error",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Disconnected => "Disconnected",
            Self::Connecting => "Connecting",
            Self::Wired => "Connected · Wired",
            Self::Wireless => "Connected · Wireless",
            Self::Simulated => "Simulated",
            Self::Error => "Connection Error",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ColorRangeKind {
    Monochrome,
    #[serde(alias = "indexed")]
    IndexedPalette,
    #[serde(alias = "4bit")]
    Rgb4Bit,
    #[default]
    #[serde(alias = "rgb8bit")]
    Rgb8Bit,
}

impl ColorRangeKind {
    pub fn parse_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "monochrome" => Self::Monochrome,
            "indexed" | "indexedpalette" => Self::IndexedPalette,
            "rgb4bit" | "4bit" => Self::Rgb4Bit,
            _ => Self::Rgb8Bit,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct LightingColorRange {
    pub kind: ColorRangeKind,
    pub bit_depth: i32,
    pub max_distinct_colors: i32,
    pub indexed_stops: Vec<String>,
    pub supports_wheel: bool,
    pub range_label: String,
}

impl Default for LightingColorRange {
    fn default() -> Self {
        Self {
            kind: ColorRangeKind::Rgb8Bit,
            bit_depth: 8,
            max_distinct_colors: 16_777_216,
            indexed_stops: Vec::new(),
            supports_wheel: true,
            range_label: "24-bit RGB (16.7M colors)".into(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct UsbMatchRule {
    pub bus: String,
    pub vid: u16,
    pub pid: u16,
    pub usage_page: Option<u16>,
    pub usage: Option<u16>,
    pub interface_num: Option<i32>,
}

#[derive(Debug, Clone, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct ModuleCapabilities {
    pub controls: bool,
    pub lighting: bool,
    pub performance: bool,
    pub macros: bool,
    pub onboard_profiles: bool,
    pub battery: bool,
    pub firmware_update: bool,
    pub telemetry: bool,
    /// Explicit opt-in for VID:PID-scoped external keyboard remapping (keyd stays default).
    pub keyboard_remap: bool,
}

/// Verification status displayed on Modules & Browse cards.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ModuleStatus {
    Tested,
    #[default]
    Untested,
    Unverified,
}

impl ModuleStatus {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Tested => "tested",
            Self::Untested => "untested",
            Self::Unverified => "unverified",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Tested => "Tested",
            Self::Untested => "Untested",
            Self::Unverified => "Placeholder",
        }
    }

    pub fn parse_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "tested" | "verified" | "stable" => Self::Tested,
            "unverified" | "placeholder" | "stub" | "experimental" | "draft" => Self::Unverified,
            _ => Self::Untested,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ModuleManifest {
    pub schema_version: i32,
    pub id: String,
    pub slug: String,
    pub name: String,
    pub manufacturer: String,
    pub description: String,
    pub category: DeviceCategory,
    pub version: String,
    pub sdk_abi: String,
    /// Strictly `"luau"` for all Perry modules.
    pub runtime: String,
    /// Luau entry script relative to module directory (defaults to `"module.luau"`).
    pub entry_script: String,
    /// Optional SVG/PNG/JPG/WebP path relative to module directory.
    pub illustration: String,
    /// Optional Home grid tile format (`"1x1"`, `"1x2"`, `"2x1"`, or `"2x2"`).
    pub card_size: String,
    /// Hardware verification tier (`tested` | `untested` | `unverified`).
    pub status: ModuleStatus,
    pub requires_internet: bool,
    pub homepage: String,
    pub matches: Vec<UsbMatchRule>,
    pub capabilities: ModuleCapabilities,
    pub permissions: Vec<String>,
    /// Empty = unrestricted HID report IDs; non-empty = strict allowlist.
    pub allowed_report_ids: Vec<u8>,
    // Runtime discovery fields:
    pub enabled: bool,
    pub install_dir: PathBuf,
}

impl Default for ModuleManifest {
    fn default() -> Self {
        Self {
            schema_version: 1,
            id: String::new(),
            slug: String::new(),
            name: String::new(),
            manufacturer: String::new(),
            description: String::new(),
            category: DeviceCategory::Other,
            version: "1.0.0".into(),
            sdk_abi: SDK_ABI_STRING.into(),
            runtime: "luau".into(),
            entry_script: "module.luau".into(),
            illustration: String::new(),
            card_size: String::new(),
            status: ModuleStatus::Untested,
            requires_internet: false,
            homepage: String::new(),
            matches: Vec::new(),
            capabilities: ModuleCapabilities::default(),
            permissions: Vec::new(),
            allowed_report_ids: Vec::new(),
            enabled: true,
            install_dir: PathBuf::new(),
        }
    }
}

fn has_control_chars(s: &str) -> bool {
    s.bytes().any(|b| b < 0x20 || b == 0x7F)
}

pub fn is_safe_identifier(s: &str, max_len: usize) -> bool {
    if s.is_empty() || s.len() > max_len {
        return false;
    }
    if s == "." || s == ".." || s.contains("..") {
        return false;
    }
    if s.starts_with('.') || s.starts_with('-') {
        return false;
    }
    s.bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'_' | b'-'))
}

pub fn is_safe_relative_subpath(rel: &str) -> bool {
    if rel.is_empty() || rel.contains('\0') || rel.contains('\\') || has_control_chars(rel) {
        return false;
    }
    let p = Path::new(rel);
    if p.is_absolute() {
        return false;
    }
    let mut has_component = false;
    for comp in p.components() {
        match comp {
            Component::Normal(seg) if !seg.is_empty() => has_component = true,
            _ => return false,
        }
    }
    has_component
}

pub fn safe_resolve_under_dir(install_dir: &Path, rel: &str) -> Option<PathBuf> {
    if rel.is_empty() || install_dir.as_os_str().is_empty() || !is_safe_relative_subpath(rel) {
        return None;
    }
    let joined = install_dir.join(rel);
    // Reject symlink escapes when both paths exist on disk.
    if let (Ok(base_c), Ok(target_c)) = (install_dir.canonicalize(), joined.canonicalize()) {
        if !target_c.starts_with(&base_c) {
            return None;
        }
    }
    Some(joined)
}

pub fn parse_u16_hex_or_dec(v: &Value, field: &str) -> Result<u16> {
    if let Some(n) = v.as_u64() {
        return u16::try_from(n)
            .map_err(|_| PerryError::Manifest(format!("Out-of-range 16-bit value for {field}")));
    }
    if let Some(n) = v.as_i64() {
        return u16::try_from(n)
            .map_err(|_| PerryError::Manifest(format!("Out-of-range 16-bit value for {field}")));
    }
    if let Some(raw) = v.as_str() {
        let s = raw.trim();
        if s.is_empty() {
            return Err(PerryError::Manifest(format!("Empty value for {field}")));
        }
        let parsed = if let Some(hex) = s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")) {
            u16::from_str_radix(hex, 16)
        } else {
            s.parse::<u16>()
        };
        return parsed.map_err(|_| {
            PerryError::Manifest(format!("Invalid hex/decimal value for {field}: '{s}'"))
        });
    }
    Err(PerryError::Manifest(format!(
        "Expected integer or hex string for {field}"
    )))
}

pub fn parse_u8_hex_or_dec(v: &Value, field: &str) -> Result<u8> {
    let val = parse_u16_hex_or_dec(v, field)?;
    u8::try_from(val)
        .map_err(|_| PerryError::Manifest(format!("Out-of-range 8-bit value for {field}")))
}

fn parse_abi_pair(abi: &str) -> Option<(i32, i32)> {
    let (a, b) = abi.split_once('.')?;
    Some((a.parse().ok()?, b.parse().ok()?))
}

pub fn parse_card_size(raw: &str) -> Option<(usize, usize)> {
    match raw.trim().to_ascii_lowercase().replace(' ', "").as_str() {
        "1x1" => Some((1, 1)),
        "1x2" => Some((1, 2)),
        "2x1" => Some((2, 1)),
        "2x2" => Some((2, 2)),
        _ => None,
    }
}

impl ModuleManifest {
    pub fn card_span(&self) -> Option<(usize, usize)> {
        if self.card_size.trim().is_empty() {
            None
        } else {
            parse_card_size(&self.card_size)
        }
    }

    pub fn validate(&self) -> Result<()> {
        if !is_safe_identifier(&self.id, 128) {
            return Err(PerryError::Manifest(
                "Module manifest 'id' must be a safe non-empty identifier (no path separators or '..')".into(),
            ));
        }
        if !is_safe_identifier(&self.slug, 96) {
            return Err(PerryError::Manifest(
                "Module manifest 'slug' must be a safe non-empty folder identifier".into(),
            ));
        }
        if self.name.is_empty() || has_control_chars(&self.name) {
            return Err(PerryError::Manifest(
                "Module manifest missing valid non-empty 'name'".into(),
            ));
        }
        if self.version.is_empty() || has_control_chars(&self.version) {
            return Err(PerryError::Manifest(
                "Module manifest missing valid 'version'".into(),
            ));
        }
        if self.sdk_abi.is_empty() {
            return Err(PerryError::Manifest(
                "Module manifest missing 'sdk_abi'".into(),
            ));
        }
        if !self.runtime.eq_ignore_ascii_case("luau") {
            return Err(PerryError::Manifest(format!(
                "Unsupported runtime '{}': Perry requires sandboxed Luau ('luau')",
                self.runtime
            )));
        }
        if self.entry_script.is_empty() || !is_safe_relative_subpath(&self.entry_script) {
            return Err(PerryError::Manifest(
                "Module manifest 'entry_script' must be a safe relative subpath (e.g. module.luau)"
                    .into(),
            ));
        }
        if !self.illustration.is_empty() && !is_safe_relative_subpath(&self.illustration) {
            return Err(PerryError::Manifest(
                "Module manifest 'illustration' must be a safe relative subpath inside the module directory".into(),
            ));
        }
        if !self.card_size.trim().is_empty() && parse_card_size(&self.card_size).is_none() {
            return Err(PerryError::Manifest(format!(
                "Invalid 'card_size' '{}': expected 1x1, 1x2, 2x1, or 2x2",
                self.card_size
            )));
        }
        for rule in &self.matches {
            if rule.bus.is_empty() || has_control_chars(&rule.bus) {
                return Err(PerryError::Manifest(
                    "Match rule requires non-empty bus".into(),
                ));
            }
            if rule.vid == 0 || rule.pid == 0 {
                return Err(PerryError::Manifest(
                    "Match rule requires non-zero vid and pid".into(),
                ));
            }
        }
        Ok(())
    }

    pub fn is_abi_compatible(&self) -> bool {
        matches!(parse_abi_pair(&self.sdk_abi), Some((maj, min)) if maj == SDK_ABI_MAJOR && min <= SDK_ABI_MINOR)
    }

    pub fn has_permission(&self, perm: &str) -> bool {
        self.permissions.iter().any(|p| p == perm)
    }

    pub fn resolved_illustration_path(&self) -> Option<PathBuf> {
        safe_resolve_under_dir(&self.install_dir, &self.illustration)
    }

    pub fn resolved_entry_script_path(&self) -> Option<PathBuf> {
        safe_resolve_under_dir(&self.install_dir, &self.entry_script)
    }

    pub fn to_json(&self) -> Value {
        let matches: Vec<Value> = self
            .matches
            .iter()
            .map(|r| {
                let mut m = serde_json::json!({
                    "bus": r.bus,
                    "vid": format!("0x{:04x}", r.vid),
                    "pid": format!("0x{:04x}", r.pid),
                });
                if let Some(up) = r.usage_page {
                    m["usage_page"] = Value::String(format!("0x{:04x}", up));
                }
                if let Some(u) = r.usage {
                    m["usage"] = Value::String(format!("0x{:04x}", u));
                }
                if let Some(iface) = r.interface_num {
                    m["interface"] = Value::from(iface);
                }
                m
            })
            .collect();
        let report_ids: Vec<Value> = self
            .allowed_report_ids
            .iter()
            .map(|id| Value::String(format!("0x{:02x}", id)))
            .collect();
        let mut obj = serde_json::json!({
            "schema_version": self.schema_version,
            "id": self.id,
            "slug": self.slug,
            "name": self.name,
            "manufacturer": self.manufacturer,
            "description": self.description,
            "category": self.category.as_str(),
            "version": self.version,
            "sdk_abi": self.sdk_abi,
            "runtime": self.runtime,
            "entry_script": self.entry_script,
            "illustration": self.illustration,
            "status": self.status.as_str(),
            "requires_internet": self.requires_internet,
            "homepage": self.homepage,
            "matches": matches,
            "capabilities": self.capabilities,
            "permissions": self.permissions,
            "allowed_report_ids": report_ids,
        });
        if !self.card_size.trim().is_empty() {
            obj["card_size"] = Value::String(self.card_size.trim().to_ascii_lowercase());
        }
        obj
    }
}

pub fn parse_module_manifest(j: &Value, install_dir: impl Into<PathBuf>) -> Result<ModuleManifest> {
    let obj = j
        .as_object()
        .ok_or_else(|| PerryError::Manifest("Manifest root must be a JSON object".into()))?;
    let install_dir = install_dir.into();

    let mut m = ModuleManifest::default();
    m.schema_version = obj
        .get("schema_version")
        .and_then(Value::as_i64)
        .unwrap_or(1) as i32;
    m.id = obj
        .get("id")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.slug = obj
        .get("slug")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    if m.slug.is_empty() && !install_dir.as_os_str().is_empty() {
        if let Some(name) = install_dir.file_name().and_then(|s| s.to_str()) {
            m.slug = name.to_string();
        }
    }
    m.name = obj
        .get("name")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.manufacturer = obj
        .get("manufacturer")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.description = obj
        .get("description")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.category = obj
        .get("category")
        .and_then(Value::as_str)
        .map(DeviceCategory::parse_lossy)
        .unwrap_or(DeviceCategory::Other);
    m.version = obj
        .get("version")
        .and_then(Value::as_str)
        .unwrap_or("1.0.0")
        .to_string();
    m.sdk_abi = obj
        .get("sdk_abi")
        .and_then(Value::as_str)
        .unwrap_or(SDK_ABI_STRING)
        .to_string();
    m.runtime = obj
        .get("runtime")
        .and_then(Value::as_str)
        .unwrap_or("luau")
        .to_string();
    m.entry_script = obj
        .get("entry_script")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    if m.entry_script.is_empty() && !install_dir.as_os_str().is_empty() {
        if install_dir.join("module.luau").exists() {
            m.entry_script = "module.luau".into();
        }
    }
    m.illustration = obj
        .get("illustration")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.card_size = obj
        .get("card_size")
        .or_else(|| obj.get("tile_size"))
        .and_then(Value::as_str)
        .unwrap_or("")
        .trim()
        .to_ascii_lowercase();
    m.status = obj
        .get("status")
        .and_then(Value::as_str)
        .map(ModuleStatus::parse_lossy)
        .unwrap_or(ModuleStatus::Untested);
    m.requires_internet = obj
        .get("requires_internet")
        .and_then(Value::as_bool)
        .unwrap_or(false);
    m.homepage = obj
        .get("homepage")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();
    m.install_dir = install_dir;

    if let Some(arr) = obj.get("matches").and_then(Value::as_array) {
        for rj in arr {
            let vid = rj
                .get("vid")
                .ok_or_else(|| PerryError::Manifest("Match rule missing 'vid'".into()))?;
            let pid = rj
                .get("pid")
                .ok_or_else(|| PerryError::Manifest("Match rule missing 'pid'".into()))?;
            let bus = rj
                .get("bus")
                .and_then(Value::as_str)
                .unwrap_or("hid")
                .to_string();
            let usage_page = match rj.get("usage_page") {
                Some(v) if !v.is_null() => Some(parse_u16_hex_or_dec(v, "usage_page")?),
                _ => None,
            };
            let usage = match rj.get("usage") {
                Some(v) if !v.is_null() => Some(parse_u16_hex_or_dec(v, "usage")?),
                _ => None,
            };
            let interface_num = rj
                .get("interface")
                .and_then(Value::as_i64)
                .map(|i| i as i32);
            m.matches.push(UsbMatchRule {
                bus,
                vid: parse_u16_hex_or_dec(vid, "vid")?,
                pid: parse_u16_hex_or_dec(pid, "pid")?,
                usage_page,
                usage,
                interface_num,
            });
        }
    }

    if let Some(cj) = obj.get("capabilities") {
        m.capabilities = serde_json::from_value(cj.clone())
            .map_err(|e| PerryError::Manifest(format!("Invalid capabilities: {e}")))?;
    }

    if let Some(perms) = obj.get("permissions").and_then(Value::as_array) {
        for p in perms {
            if let Some(ps) = p.as_str() {
                m.permissions.push(ps.to_string());
            }
        }
    }

    if let Some(rids) = obj.get("allowed_report_ids").and_then(Value::as_array) {
        for r in rids {
            m.allowed_report_ids
                .push(parse_u8_hex_or_dec(r, "allowed_report_ids")?);
        }
    }

    m.validate()?;
    Ok(m)
}

pub fn load_module_manifest_file(path: &Path) -> Result<ModuleManifest> {
    let text = std::fs::read_to_string(path)?;
    let val: Value = serde_json::from_str(&text)?;
    let dir = path.parent().unwrap_or_else(|| Path::new(""));
    parse_module_manifest(&val, dir)
}

#[derive(Debug, Clone, Default)]
pub struct DeviceConnectionInfo {
    pub status: ConnectionStatus,
    pub transport_name: String,
    pub device_path: String,
    pub vid: u16,
    pub pid: u16,
    pub serial: String,
    pub firmware_version: String,
    pub battery_percent: Option<i32>,
    pub charging: bool,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct MacroEvent {
    pub kind: String,
    pub value: String,
    pub delay_ms: i32,
}

impl Default for MacroEvent {
    fn default() -> Self {
        Self {
            kind: "key_down".into(),
            value: "KEY_A".into(),
            delay_ms: 20,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum MacroBackend {
    #[default]
    #[serde(alias = "host", alias = "HostDaemon")]
    HostDaemon,
    #[serde(alias = "onboard", alias = "OnboardFirmware")]
    OnboardFirmware,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct MacroDef {
    pub id: String,
    pub name: String,
    pub repeat: String,
    pub repeat_count: i32,
    pub backend: MacroBackend,
    pub events: Vec<MacroEvent>,
}

impl Default for MacroDef {
    fn default() -> Self {
        Self {
            id: String::new(),
            name: "Macro".into(),
            repeat: "once".into(),
            repeat_count: 1,
            backend: MacroBackend::HostDaemon,
            events: Vec::new(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct ColorPreset {
    pub id: String,
    pub name: String,
    pub primary_color: String,
    pub palette: Vec<String>,
    pub enabled_mask: u32,
    pub builtin: bool,
}

impl Default for ColorPreset {
    fn default() -> Self {
        Self {
            id: String::new(),
            name: "Preset".into(),
            primary_color: "#0077FF".into(),
            palette: Vec::new(),
            enabled_mask: 0x7F,
            builtin: false,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ProfileStorageKind {
    #[default]
    #[serde(alias = "host", alias = "HostSide")]
    HostSide,
    #[serde(alias = "onboard", alias = "OnboardFirmware")]
    OnboardFirmware,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct PerryProfile {
    pub id: String,
    pub name: String,
    pub module_id: String,
    pub category: DeviceCategory,
    pub storage_kind: ProfileStorageKind,
    pub onboard_slot: i32,
    pub module_state: Value,
}

impl Default for PerryProfile {
    fn default() -> Self {
        Self {
            id: String::new(),
            name: "Default".into(),
            module_id: String::new(),
            category: DeviceCategory::Other,
            storage_kind: ProfileStorageKind::HostSide,
            onboard_slot: -1,
            module_state: Value::Object(serde_json::Map::new()),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct AppPreferences {
    pub theme: String,
    pub color_palette: String,
    pub density: String,
    pub animations: bool,
    pub catalog_url: String,
    pub last_opened_module_id: String,
    pub services: crate::backends::ServicesPreferences,
}

impl Default for AppPreferences {
    fn default() -> Self {
        Self {
            theme: "dark".into(),
            color_palette: "perry".into(),
            density: "comfortable".into(),
            animations: true,
            catalog_url: DEFAULT_CATALOG_URL.into(),
            last_opened_module_id: String::new(),
            services: crate::backends::ServicesPreferences::default(),
        }
    }
}

pub fn is_valid_hex_color(hex: &str) -> bool {
    let b = hex.as_bytes();
    b.len() == 7 && b[0] == b'#' && b[1..].iter().all(|c| c.is_ascii_hexdigit())
}

pub fn normalize_hex_color(hex: &str) -> Result<String> {
    let s = if hex.len() == 6 && !hex.starts_with('#') {
        format!("#{hex}")
    } else {
        hex.to_string()
    };
    if !is_valid_hex_color(&s) {
        return Err(PerryError::Validation(format!("Invalid hex color: {hex}")));
    }
    Ok(s.to_ascii_uppercase())
}
