use crate::types::{ConnectionStatus, DeviceCategory};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet, HashMap};

/// Optional backend services that can supply devices and/or capabilities to Perry.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum BackendKind {
    LuauModule,
    Libratbag,
    OpenRazer,
    OpenRgb,
    HeadsetControl,
}

impl BackendKind {
    pub const EXTERNAL_SERVICES: [Self; 4] = [
        Self::HeadsetControl,
        Self::OpenRgb,
        Self::Libratbag,
        Self::OpenRazer,
    ];

    pub fn as_str(self) -> &'static str {
        match self {
            Self::LuauModule => "luau",
            Self::Libratbag => "libratbag",
            Self::OpenRazer => "openrazer",
            Self::OpenRgb => "openrgb",
            Self::HeadsetControl => "headsetcontrol",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::LuauModule => "Luau Module",
            Self::Libratbag => "libratbag",
            Self::OpenRazer => "OpenRazer",
            Self::OpenRgb => "OpenRGB",
            Self::HeadsetControl => "HeadsetControl",
        }
    }

    pub fn description(self) -> &'static str {
        match self {
            Self::LuauModule => "Sandboxed Perry module via local hidraw broker",
            Self::Libratbag => "Mainstream mice via ratbagd D-Bus service",
            Self::OpenRazer => "Razer peripherals via openrazer-daemon D-Bus service",
            Self::OpenRgb => "RGB lighting across devices via OpenRGB SDK server",
            Self::HeadsetControl => "Headset battery, sidetone & lights via HeadsetControl CLI",
        }
    }

    pub fn is_external_service(self) -> bool {
        self != Self::LuauModule
    }
}

/// Functional capability domains that can be owned independently per device.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum CapabilityDomain {
    Controls,
    Performance,
    Lighting,
    Audio,
    Macros,
    DeviceInfo,
}

impl CapabilityDomain {
    pub const ALL: [Self; 6] = [
        Self::Controls,
        Self::Performance,
        Self::Lighting,
        Self::Audio,
        Self::Macros,
        Self::DeviceInfo,
    ];

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Controls => "controls",
            Self::Performance => "perf",
            Self::Lighting => "lighting",
            Self::Audio => "audio",
            Self::Macros => "macros",
            Self::DeviceInfo => "device",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Controls => "Controls",
            Self::Performance => "Performance",
            Self::Lighting => "Lighting",
            Self::Audio => "Audio",
            Self::Macros => "Macros",
            Self::DeviceInfo => "Device Info",
        }
    }

    pub fn parse_lossy(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "controls" => Some(Self::Controls),
            "perf" | "performance" => Some(Self::Performance),
            "lighting" | "rgb" => Some(Self::Lighting),
            "audio" => Some(Self::Audio),
            "macros" => Some(Self::Macros),
            "device" | "deviceinfo" | "info" => Some(Self::DeviceInfo),
            _ => None,
        }
    }
}

/// Live availability state for an optional external service.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ServiceState {
    Disabled,
    #[default]
    NotInstalled,
    NotRunning,
    Connected,
    Error,
}

impl ServiceState {
    pub fn label(self) -> &'static str {
        match self {
            Self::Disabled => "Disabled",
            Self::NotInstalled => "Not installed",
            Self::NotRunning => "Not running",
            Self::Connected => "Connected",
            Self::Error => "Error",
        }
    }
}

#[derive(Debug, Clone)]
pub struct ServiceProbeStatus {
    pub kind: BackendKind,
    pub enabled: bool,
    pub state: ServiceState,
    pub device_count: usize,
    pub detail: String,
}

impl ServiceProbeStatus {
    pub fn new(kind: BackendKind, enabled: bool, state: ServiceState, detail: impl Into<String>) -> Self {
        Self {
            kind,
            enabled,
            state,
            device_count: 0,
            detail: detail.into(),
        }
    }
}

/// Persisted settings for optional external services and cross-service merging.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct ServicesPreferences {
    pub enable_headsetcontrol: bool,
    pub enable_openrgb: bool,
    pub openrgb_host: String,
    pub openrgb_port: u16,
    pub enable_libratbag: bool,
    pub enable_openrazer: bool,
    pub merge_same_devices: bool,
    pub split_endpoint_ids: Vec<String>,
    /// Optional manual links: `endpoint_id -> group_key`.
    pub manual_links: BTreeMap<String, String>,
    /// Per-device domain routing overrides: `unified_id -> { domain_str -> endpoint_id }`.
    pub domain_overrides: BTreeMap<String, BTreeMap<String, String>>,
    /// External service endpoint IDs unchecked by the user in Installed Modules.
    pub disabled_endpoint_ids: Vec<String>,
}

impl Default for ServicesPreferences {
    fn default() -> Self {
        Self {
            enable_headsetcontrol: true,
            enable_openrgb: true,
            openrgb_host: "127.0.0.1".into(),
            openrgb_port: 6742,
            enable_libratbag: true,
            enable_openrazer: true,
            merge_same_devices: true,
            split_endpoint_ids: Vec::new(),
            manual_links: BTreeMap::new(),
            domain_overrides: BTreeMap::new(),
            disabled_endpoint_ids: Vec::new(),
        }
    }
}

impl ServicesPreferences {
    pub fn is_endpoint_enabled(&self, endpoint_id: &str) -> bool {
        !self.disabled_endpoint_ids.iter().any(|id| id == endpoint_id)
    }

    pub fn set_endpoint_enabled(&mut self, endpoint_id: &str, enabled: bool) {
        if enabled {
            self.disabled_endpoint_ids.retain(|id| id != endpoint_id);
        } else if self.is_endpoint_enabled(endpoint_id) {
            self.disabled_endpoint_ids.push(endpoint_id.to_string());
        }
    }
    pub fn is_service_enabled(&self, kind: BackendKind) -> bool {
        match kind {
            BackendKind::LuauModule => true,
            BackendKind::HeadsetControl => self.enable_headsetcontrol,
            BackendKind::OpenRgb => self.enable_openrgb,
            BackendKind::Libratbag => self.enable_libratbag,
            BackendKind::OpenRazer => self.enable_openrazer,
        }
    }

    pub fn set_service_enabled(&mut self, kind: BackendKind, enabled: bool) {
        match kind {
            BackendKind::LuauModule => {}
            BackendKind::HeadsetControl => self.enable_headsetcontrol = enabled,
            BackendKind::OpenRgb => self.enable_openrgb = enabled,
            BackendKind::Libratbag => self.enable_libratbag = enabled,
            BackendKind::OpenRazer => self.enable_openrazer = enabled,
        }
    }

    pub fn is_split(&self, endpoint_id: &str) -> bool {
        self.split_endpoint_ids.iter().any(|s| s == endpoint_id)
    }

    pub fn split_endpoints(&mut self, endpoint_ids: &[String]) {
        for id in endpoint_ids {
            self.manual_links.remove(id);
            if !self.is_split(id) {
                self.split_endpoint_ids.push(id.clone());
            }
        }
    }

    pub fn link_endpoints(&mut self, endpoint_id_a: &str, endpoint_id_b: &str) {
        let group = self
            .manual_links
            .get(endpoint_id_a)
            .cloned()
            .or_else(|| self.manual_links.get(endpoint_id_b).cloned())
            .unwrap_or_else(|| format!("link:{endpoint_id_a}"));
        self.split_endpoint_ids
            .retain(|id| id != endpoint_id_a && id != endpoint_id_b);
        self.manual_links.insert(endpoint_id_a.to_string(), group.clone());
        self.manual_links.insert(endpoint_id_b.to_string(), group);
    }

    pub fn set_domain_owner(
        &mut self,
        unified_id: &str,
        domain: CapabilityDomain,
        endpoint_id: &str,
    ) {
        self.domain_overrides
            .entry(unified_id.to_string())
            .or_default()
            .insert(domain.as_str().to_string(), endpoint_id.to_string());
    }
}

/// A single discovered device endpoint provided by one backend service.
#[derive(Debug, Clone)]
pub struct BackendEndpoint {
    pub endpoint_id: String,
    pub backend: BackendKind,
    pub display_name: String,
    pub manufacturer: String,
    pub category: DeviceCategory,
    pub vid: Option<u16>,
    pub pid: Option<u16>,
    pub serial: Option<String>,
    pub domains: Vec<CapabilityDomain>,
    pub battery_percent: Option<i32>,
    pub charging: bool,
    pub status: ConnectionStatus,
    pub detail: String,
    /// True only for Luau modules whose manifest/status is verified (`tested`).
    pub trusted_luau_tested: bool,
}

impl BackendEndpoint {
    pub fn has_domain(&self, domain: CapabilityDomain) -> bool {
        self.domains.contains(&domain)
    }

    pub fn normalized_serial(&self) -> Option<String> {
        let s = self.serial.as_deref()?.trim().to_ascii_lowercase();
        if s.len() >= 4 && s != "0000" && s != "unknown" && s != "n/a" {
            Some(s)
        } else {
            None
        }
    }

    pub fn vid_pid(&self) -> Option<(u16, u16)> {
        match (self.vid, self.pid) {
            (Some(v), Some(p)) if v != 0 && p != 0 => Some((v, p)),
            _ => None,
        }
    }
}

/// A device entry presented to the user — either standalone or merged from multiple backends.
#[derive(Debug, Clone)]
pub struct UnifiedDevice {
    pub id: String,
    pub display_name: String,
    pub manufacturer: String,
    pub category: DeviceCategory,
    pub vid: Option<u16>,
    pub pid: Option<u16>,
    pub serial: Option<String>,
    pub endpoints: Vec<BackendEndpoint>,
    pub domain_owners: BTreeMap<CapabilityDomain, String>,
    pub battery_percent: Option<i32>,
    pub charging: bool,
    pub status: ConnectionStatus,
    pub is_merged: bool,
}

impl UnifiedDevice {
    pub fn owner_for(&self, domain: CapabilityDomain) -> Option<&BackendEndpoint> {
        let id = self.domain_owners.get(&domain)?;
        self.endpoints.iter().find(|ep| &ep.endpoint_id == id)
    }

    pub fn candidates_for(&self, domain: CapabilityDomain) -> Vec<&BackendEndpoint> {
        self.endpoints
            .iter()
            .filter(|ep| ep.has_domain(domain))
            .collect()
    }

    pub fn source_badges(&self) -> Vec<BackendKind> {
        let mut seen = BTreeSet::new();
        let mut out = Vec::new();
        for ep in &self.endpoints {
            if seen.insert(ep.backend) {
                out.push(ep.backend);
            }
        }
        out
    }

    pub fn has_domain(&self, domain: CapabilityDomain) -> bool {
        self.domain_owners.contains_key(&domain)
    }
}

fn default_priority(domain: CapabilityDomain, ep: &BackendEndpoint) -> i32 {
    match domain {
        CapabilityDomain::Controls | CapabilityDomain::Performance => match ep.backend {
            BackendKind::LuauModule if ep.trusted_luau_tested => 0,
            BackendKind::Libratbag => 1,
            BackendKind::OpenRazer => 2,
            BackendKind::LuauModule => 3,
            _ => 10,
        },
        CapabilityDomain::Lighting => match ep.backend {
            BackendKind::OpenRgb => 0,
            BackendKind::OpenRazer => 1,
            BackendKind::Libratbag => 2,
            BackendKind::LuauModule => 3,
            BackendKind::HeadsetControl => 4,
        },
        CapabilityDomain::Audio => match ep.backend {
            BackendKind::HeadsetControl => 0,
            BackendKind::OpenRazer => 1,
            BackendKind::LuauModule => 2,
            _ => 10,
        },
        CapabilityDomain::Macros => match ep.backend {
            BackendKind::LuauModule => 0,
            BackendKind::Libratbag => 1,
            BackendKind::OpenRazer => 2,
            _ => 10,
        },
        CapabilityDomain::DeviceInfo => {
            let battery_bonus = if ep.battery_percent.is_some() { 0 } else { 10 };
            let base = match ep.backend {
                BackendKind::LuauModule => 0,
                BackendKind::HeadsetControl => 1,
                BackendKind::Libratbag => 2,
                BackendKind::OpenRazer => 3,
                BackendKind::OpenRgb => 4,
            };
            battery_bonus + base
        }
    }
}

fn build_unified(
    group_key: String,
    endpoints: Vec<BackendEndpoint>,
    prefs: &ServicesPreferences,
) -> UnifiedDevice {
    let is_merged = endpoints.len() > 1;
    let overrides = prefs.domain_overrides.get(&group_key);

    let mut domain_owners = BTreeMap::new();
    for domain in CapabilityDomain::ALL {
        let mut candidates: Vec<&BackendEndpoint> = endpoints
            .iter()
            .filter(|ep| ep.has_domain(domain))
            .collect();
        if candidates.is_empty() {
            continue;
        }
        // Check explicit user override first.
        if let Some(ov_id) = overrides.and_then(|m| m.get(domain.as_str())) {
            if let Some(found) = candidates.iter().find(|ep| &ep.endpoint_id == ov_id) {
                domain_owners.insert(domain, found.endpoint_id.clone());
                continue;
            }
        }
        candidates.sort_by_key(|ep| (default_priority(domain, ep), &ep.endpoint_id));
        domain_owners.insert(domain, candidates[0].endpoint_id.clone());
    }

    // Pick best representative metadata.
    let primary = domain_owners
        .get(&CapabilityDomain::Controls)
        .or_else(|| domain_owners.get(&CapabilityDomain::Audio))
        .or_else(|| domain_owners.get(&CapabilityDomain::Performance))
        .or_else(|| domain_owners.get(&CapabilityDomain::DeviceInfo))
        .and_then(|id| endpoints.iter().find(|ep| &ep.endpoint_id == id))
        .unwrap_or(&endpoints[0]);

    let battery_ep = endpoints
        .iter()
        .find(|ep| ep.battery_percent.is_some());
    let battery_percent = battery_ep.and_then(|ep| ep.battery_percent);
    let charging = battery_ep.is_some_and(|ep| ep.charging);
    let display_name = primary.display_name.clone();
    let category = endpoints
        .iter()
        .map(|ep| ep.category)
        .find(|c| *c != DeviceCategory::Other)
        .unwrap_or(primary.category);
    let manufacturer = endpoints
        .iter()
        .map(|ep| ep.manufacturer.as_str())
        .find(|m| !m.trim().is_empty())
        .unwrap_or("")
        .to_string();
    let vid = endpoints.iter().find_map(|ep| ep.vid.filter(|&v| v != 0));
    let pid = endpoints.iter().find_map(|ep| ep.pid.filter(|&p| p != 0));
    let serial = endpoints.iter().find_map(|ep| ep.normalized_serial());

    let status = if endpoints
        .iter()
        .any(|ep| matches!(ep.status, ConnectionStatus::Wired | ConnectionStatus::Wireless))
    {
        ConnectionStatus::Wired
    } else if endpoints
        .iter()
        .any(|ep| ep.status == ConnectionStatus::Simulated)
    {
        ConnectionStatus::Simulated
    } else {
        primary.status
    };

    UnifiedDevice {
        id: group_key,
        display_name,
        manufacturer,
        category,
        vid,
        pid,
        serial,
        endpoints,
        domain_owners,
        battery_percent,
        charging,
        status,
        is_merged,
    }
}

/// Merge discovered backend endpoints into [`UnifiedDevice`] entries using strict
/// identity matching:
/// 1. Manual user link (highest priority)
/// 2. Unique non-empty serial number (when unique per backend)
/// 3. Unique USB `VID:PID` (only when each backend reports at most 1 instance —
///    two identical mice without serials stay separate)
pub fn merge_endpoints(
    endpoints: Vec<BackendEndpoint>,
    prefs: &ServicesPreferences,
) -> Vec<UnifiedDevice> {
    if !prefs.merge_same_devices {
        return endpoints
            .into_iter()
            .map(|ep| {
                let id = ep.endpoint_id.clone();
                build_unified(id, vec![ep], prefs)
            })
            .collect();
    }

    // Count occurrences of (backend, serial) and (backend, vid, pid) so duplicates
    // inside the same service never collapse together.
    let mut serial_counts: HashMap<(BackendKind, String), usize> = HashMap::new();
    let mut vp_counts: HashMap<(BackendKind, u16, u16), usize> = HashMap::new();
    for ep in &endpoints {
        if prefs.is_split(&ep.endpoint_id) {
            continue;
        }
        if let Some(sn) = ep.normalized_serial() {
            *serial_counts.entry((ep.backend, sn)).or_insert(0) += 1;
        }
        if let Some((v, p)) = ep.vid_pid() {
            *vp_counts.entry((ep.backend, v, p)).or_insert(0) += 1;
        }
    }

    let mut groups: BTreeMap<String, Vec<BackendEndpoint>> = BTreeMap::new();
    for ep in endpoints {
        let key = if let Some(manual_key) = prefs.manual_links.get(&ep.endpoint_id) {
            manual_key.clone()
        } else if prefs.is_split(&ep.endpoint_id) {
            format!("solo:{}", ep.endpoint_id)
        } else if let Some(sn) = ep
            .normalized_serial()
            .filter(|sn| serial_counts.get(&(ep.backend, sn.clone())).copied() == Some(1))
        {
            format!("sn:{sn}")
        } else if let Some((v, p)) = ep
            .vid_pid()
            .filter(|&(v, p)| vp_counts.get(&(ep.backend, v, p)).copied() == Some(1))
        {
            format!("usb:{v:04x}:{p:04x}")
        } else {
            format!("solo:{}", ep.endpoint_id)
        };
        groups.entry(key).or_default().push(ep);
    }

    groups
        .into_iter()
        .map(|(k, eps)| build_unified(k, eps, prefs))
        .collect()
}

/// Catalog entry metadata for an optional external service shown in Browse Modules.
#[derive(Debug, Clone)]
pub struct ServiceCatalogEntry {
    pub id: &'static str,
    pub source: BackendKind,
    pub name: &'static str,
    pub manufacturer: &'static str,
    pub category: DeviceCategory,
    pub description: &'static str,
    pub device_range: &'static str,
    pub settings_provided: &'static [&'static str],
    pub setup_note: &'static str,
    pub upstream_url: &'static str,
}

/// Built-in catalogue entries describing the 4 optional external services and the
/// device ecosystems they unlock in Perry.
pub fn service_catalog_entries() -> &'static [ServiceCatalogEntry] {
    &[
        ServiceCatalogEntry {
            id: "service.libratbag",
            source: BackendKind::Libratbag,
            name: "libratbag Mice",
            manufacturer: "libratbag (ratbagd)",
            category: DeviceCategory::Mouse,
            description: "Mainstream gaming mice via ratbagd D-Bus.",
            device_range: "Logitech (G-series, MX), Razer (selected), SteelSeries, Glorious, Corsair, ASUS ROG, Roccat, Cooler Master, Etekcity, G.Skill & more gaming mice.",
            settings_provided: &[
                "DPI Stages & Active Stage",
                "USB Polling Rate",
                "Button Remapping",
                "LED Color & Brightness",
                "Onboard Profiles",
            ],
            setup_note: "Runs the ratbagd system service over D-Bus. Enable with: sudo systemctl enable --now ratbagd",
            upstream_url: "https://github.com/libratbag/libratbag",
        },
        ServiceCatalogEntry {
            id: "service.openrgb",
            source: BackendKind::OpenRgb,
            name: "OpenRGB Lighting",
            manufacturer: "OpenRGB SDK",
            category: DeviceCategory::Other,
            description: "Unified RGB lighting across PC parts & peripherals.",
            device_range: "Motherboards, RAM, GPUs, keyboards, mice, headsets, fans, AIO coolers & LED strips across ASUS, Corsair, Logitech, Razer, MSI, Gigabyte, HyperX, SteelSeries & more.",
            settings_provided: &[
                "Solid / Direct RGB Color",
                "Per-Controller Sync",
                "Turn LEDs Off",
                "Merges with libratbag / Luau Controls",
            ],
            setup_note: "Start the OpenRGB SDK server locally (port 6742): openrgb --server",
            upstream_url: "https://github.com/CalcProgrammer1/OpenRGB",
        },
        ServiceCatalogEntry {
            id: "service.openrazer",
            source: BackendKind::OpenRazer,
            name: "OpenRazer Suite",
            manufacturer: "OpenRazer",
            category: DeviceCategory::Keyboard,
            description: "Razer keyboards, mice, headsets & accessories.",
            device_range: "Razer mice (DeathAdder, Viper, Basilisk, Naga), keyboards (BlackWidow, Huntsman), headsets (Kraken, BlackShark), keypads (Tartarus), mousemats & charging docks.",
            settings_provided: &[
                "DPI & Max DPI",
                "USB Polling Rate",
                "RGB Color & Brightness",
                "Battery % & Charging State",
                "Power Off LEDs",
            ],
            setup_note: "Requires openrazer kernel driver (DKMS) + openrazer-daemon, and your user in the plugdev/openrazer group.",
            upstream_url: "https://github.com/openrazer/openrazer",
        },
        ServiceCatalogEntry {
            id: "service.headsetcontrol",
            source: BackendKind::HeadsetControl,
            name: "HeadsetControl Audio",
            manufacturer: "HeadsetControl",
            category: DeviceCategory::Headset,
            description: "Headset battery, sidetone & LED controls.",
            device_range: "SteelSeries Arctis / Nova, Logitech G-series, Corsair Void / HS / Virtuoso, HyperX Cloud, Razer, Audeze, Roccat & Jabra wireless/USB gaming headsets.",
            settings_provided: &[
                "Battery % & Charging Status",
                "Sidetone (Mic Monitoring 0–128)",
                "Headset Lights On / Off",
            ],
            setup_note: "No background daemon needed — Perry invokes `headsetcontrol -o json` on demand.",
            upstream_url: "https://github.com/Sapd/HeadsetControl",
        },
    ]
}

pub fn is_binary_installed(bin: &str) -> bool {
    let in_path = std::env::var_os("PATH")
        .map(|paths| std::env::split_paths(&paths).any(|dir| dir.join(bin).is_file()))
        .unwrap_or(false);
    if in_path {
        return true;
    }
    ["/usr/bin", "/usr/sbin", "/usr/local/bin", "/usr/libexec", "/usr/lib"]
        .iter()
        .any(|dir| std::path::Path::new(dir).join(bin).is_file())
}

fn which_exists(bin: &str) -> bool {
    is_binary_installed(bin)
}

pub fn service_package_name(kind: BackendKind) -> Result<&'static str, String> {
    if which_exists("pacman") {
        match kind {
            BackendKind::Libratbag => Ok("libratbag"),
            BackendKind::OpenRgb => Ok("openrgb"),
            BackendKind::OpenRazer => Ok("openrazer-daemon"),
            BackendKind::HeadsetControl => Ok("headsetcontrol"),
            BackendKind::LuauModule => Err("Luau modules uninstall from Modules".into()),
        }
    } else if which_exists("apt-get") {
        match kind {
            BackendKind::Libratbag => Ok("ratbagd"),
            BackendKind::OpenRgb => Ok("openrgb"),
            BackendKind::OpenRazer => Ok("openrazer-meta"),
            BackendKind::HeadsetControl => Ok("headsetcontrol"),
            BackendKind::LuauModule => Err("Luau modules uninstall from Modules".into()),
        }
    } else if which_exists("dnf") {
        match kind {
            BackendKind::Libratbag => Ok("libratbag-ratbagd"),
            BackendKind::OpenRgb => Ok("openrgb"),
            BackendKind::OpenRazer => Ok("openrazer-meta"),
            BackendKind::HeadsetControl => Ok("headsetcontrol"),
            BackendKind::LuauModule => Err("Luau modules uninstall from Modules".into()),
        }
    } else if which_exists("zypper") {
        match kind {
            BackendKind::Libratbag => Ok("ratbagd"),
            BackendKind::OpenRgb => Ok("openrgb"),
            BackendKind::OpenRazer => Ok("openrazer-meta"),
            BackendKind::HeadsetControl => Ok("headsetcontrol"),
            BackendKind::LuauModule => Err("Luau modules uninstall from Modules".into()),
        }
    } else {
        Err(format!(
            "Could not detect pacman, apt-get, dnf, or zypper. Please manage {} manually.",
            kind.label()
        ))
    }
}

/// Checks whether an external service binary / D-Bus activation file / Flatpak export exists locally.
pub fn is_service_installed(kind: BackendKind) -> bool {
    match kind {
        BackendKind::LuauModule => true,
        BackendKind::HeadsetControl => is_binary_installed("headsetcontrol"),
        BackendKind::OpenRgb => {
            is_binary_installed("openrgb")
                || std::path::Path::new("/var/lib/flatpak/exports/bin/org.openrgb.OpenRGB").is_file()
                || std::env::var_os("HOME")
                    .map(|h| {
                        std::path::PathBuf::from(h)
                            .join(".local/share/flatpak/exports/bin/org.openrgb.OpenRGB")
                            .is_file()
                    })
                    .unwrap_or(false)
        }
        BackendKind::Libratbag => {
            is_binary_installed("ratbagd")
                || std::path::Path::new(
                    "/usr/share/dbus-1/system-services/org.freedesktop.ratbag1.service",
                )
                .is_file()
                || std::path::Path::new("/usr/lib/ratbagd").is_file()
        }
        BackendKind::OpenRazer => {
            is_binary_installed("openrazer-daemon")
                || std::path::Path::new("/usr/share/dbus-1/services/org.razer.service").is_file()
                || std::path::Path::new("/usr/lib/openrazer/openrazer-daemon").is_file()
        }
    }
}

/// Returns the `(manager_bin, args_vec)` to install an optional external service package
/// on the detected Linux distribution using safe non-shell `pkexec` invocation.
pub fn service_install_command(kind: BackendKind) -> Result<(&'static str, Vec<&'static str>), String> {
    let pkg = service_package_name(kind)?;
    if which_exists("pacman") {
        Ok(("pacman", vec!["-S", "--needed", "--noconfirm", pkg]))
    } else if which_exists("apt-get") {
        Ok(("apt-get", vec!["install", "-y", pkg]))
    } else if which_exists("dnf") {
        Ok(("dnf", vec!["install", "-y", pkg]))
    } else if which_exists("zypper") {
        Ok(("zypper", vec!["--non-interactive", "install", pkg]))
    } else {
        Err(format!(
            "Could not detect pacman, apt-get, dnf, or zypper. Please install {} manually.",
            kind.label()
        ))
    }
}

/// Returns the `(manager_bin, args_vec)` to uninstall an optional external service package
/// safely via `pkexec` (no shell interpolation, never auto-removes unrelated shared deps).
pub fn service_uninstall_command(kind: BackendKind) -> Result<(&'static str, Vec<&'static str>), String> {
    let pkg = service_package_name(kind)?;
    if which_exists("pacman") {
        Ok(("pacman", vec!["-R", "--noconfirm", pkg]))
    } else if which_exists("apt-get") {
        Ok(("apt-get", vec!["remove", "-y", pkg]))
    } else if which_exists("dnf") {
        Ok(("dnf", vec!["remove", "-y", pkg]))
    } else if which_exists("zypper") {
        Ok(("zypper", vec!["--non-interactive", "remove", pkg]))
    } else {
        Err(format!(
            "Could not detect pacman, apt-get, dnf, or zypper. Please uninstall {} manually.",
            kind.label()
        ))
    }
}

fn run_pkexec_pm(kind: BackendKind, verb: &str, pm: &str, args: &[&str]) -> Result<String, String> {
    let out = std::process::Command::new("pkexec")
        .arg(pm)
        .args(args)
        .stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .output()
        .map_err(|e| {
            if e.kind() == std::io::ErrorKind::NotFound {
                "pkexec not found; please install polkit or manage the package manually.".into()
            } else {
                format!("Failed to launch pkexec: {e}")
            }
        })?;
    if out.status.success() {
        Ok(format!("{verb} {} via {pm}", kind.label()))
    } else {
        let stderr = String::from_utf8_lossy(&out.stderr);
        let msg = stderr
            .trim()
            .lines()
            .last()
            .unwrap_or("Operation cancelled or failed");
        Err(format!("{} {verb} failed: {msg}", kind.label()))
    }
}

/// Installs an optional external service package using `pkexec` (no shell interpolation).
pub fn install_external_service(kind: BackendKind) -> Result<String, String> {
    let (pm, args) = service_install_command(kind)?;
    run_pkexec_pm(kind, "Installed", pm, &args)
}

/// Uninstalls an optional external service package using `pkexec` (no shell interpolation).
pub fn uninstall_external_service(kind: BackendKind) -> Result<String, String> {
    let (pm, args) = service_uninstall_command(kind)?;
    run_pkexec_pm(kind, "Uninstalled", pm, &args)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ep(
        id: &str,
        backend: BackendKind,
        name: &str,
        vid: Option<u16>,
        pid: Option<u16>,
        serial: Option<&str>,
        domains: &[CapabilityDomain],
    ) -> BackendEndpoint {
        BackendEndpoint {
            endpoint_id: id.into(),
            backend,
            display_name: name.into(),
            manufacturer: String::new(),
            category: DeviceCategory::Mouse,
            vid,
            pid,
            serial: serial.map(str::to_string),
            domains: domains.to_vec(),
            battery_percent: None,
            charging: false,
            status: ConnectionStatus::Wired,
            detail: String::new(),
            trusted_luau_tested: false,
        }
    }

    #[test]
    fn merges_same_device_with_domain_routing() {
        let prefs = ServicesPreferences::default();
        let ratbag = ep(
            "ratbag:g502",
            BackendKind::Libratbag,
            "Logitech G502",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[
                CapabilityDomain::Controls,
                CapabilityDomain::Performance,
                CapabilityDomain::Lighting,
            ],
        );
        let openrgb = ep(
            "openrgb:0",
            BackendKind::OpenRgb,
            "G502 HERO",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Lighting],
        );

        let merged = merge_endpoints(vec![ratbag, openrgb], &prefs);
        assert_eq!(merged.len(), 1);
        let dev = &merged[0];
        assert!(dev.is_merged);
        assert_eq!(
            dev.owner_for(CapabilityDomain::Controls).unwrap().backend,
            BackendKind::Libratbag
        );
        assert_eq!(
            dev.owner_for(CapabilityDomain::Performance).unwrap().backend,
            BackendKind::Libratbag
        );
        // OpenRGB wins Lighting by default.
        assert_eq!(
            dev.owner_for(CapabilityDomain::Lighting).unwrap().backend,
            BackendKind::OpenRgb
        );
    }

    #[test]
    fn duplicate_vid_pid_without_serial_stays_separate() {
        let prefs = ServicesPreferences::default();
        let m1 = ep(
            "ratbag:1",
            BackendKind::Libratbag,
            "G502 #1",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Controls],
        );
        let m2 = ep(
            "ratbag:2",
            BackendKind::Libratbag,
            "G502 #2",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Controls],
        );
        let rgb = ep(
            "openrgb:0",
            BackendKind::OpenRgb,
            "G502 RGB",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Lighting],
        );
        let res = merge_endpoints(vec![m1, m2, rgb], &prefs);
        assert_eq!(res.len(), 3);
        assert!(res.iter().all(|d| !d.is_merged));
    }

    #[test]
    fn split_and_manual_link_and_override_work() {
        let mut prefs = ServicesPreferences::default();
        prefs.split_endpoints(&["openrgb:0".to_string()]);
        let a = ep(
            "ratbag:g502",
            BackendKind::Libratbag,
            "G502",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Controls, CapabilityDomain::Lighting],
        );
        let b = ep(
            "openrgb:0",
            BackendKind::OpenRgb,
            "G502 RGB",
            Some(0x046d),
            Some(0xc08b),
            None,
            &[CapabilityDomain::Lighting],
        );
        let split_res = merge_endpoints(vec![a.clone(), b.clone()], &prefs);
        assert_eq!(split_res.len(), 2);

        // Now manually link them and override Lighting back to libratbag.
        prefs.link_endpoints("ratbag:g502", "openrgb:0");
        let linked = merge_endpoints(vec![a.clone(), b.clone()], &prefs);
        assert_eq!(linked.len(), 1);
        prefs.set_domain_owner(&linked[0].id, CapabilityDomain::Lighting, "ratbag:g502");
        let overridden = merge_endpoints(vec![a, b], &prefs);
        assert_eq!(
            overridden[0]
                .owner_for(CapabilityDomain::Lighting)
                .unwrap()
                .backend,
            BackendKind::Libratbag
        );
    }

    #[test]
    fn merge_toggle_off_shows_every_endpoint_separately() {
        let mut prefs = ServicesPreferences::default();
        prefs.merge_same_devices = false;
        let a = ep(
            "ratbag:1",
            BackendKind::Libratbag,
            "G502",
            Some(0x046d),
            Some(0xc08b),
            Some("SN12345"),
            &[CapabilityDomain::Controls],
        );
        let b = ep(
            "openrgb:0",
            BackendKind::OpenRgb,
            "G502",
            Some(0x046d),
            Some(0xc08b),
            Some("SN12345"),
            &[CapabilityDomain::Lighting],
        );
        let res = merge_endpoints(vec![a, b], &prefs);
        assert_eq!(res.len(), 2);
    }
}
