pub mod headsetcontrol;
pub mod openrgb;
pub mod dbus_services;

use crate::backends::{BackendEndpoint, BackendKind, ServiceProbeStatus, ServiceState, ServicesPreferences};

#[derive(Debug, Clone, Default)]
pub struct ExternalProbeResult {
    pub statuses: Vec<ServiceProbeStatus>,
    pub endpoints: Vec<BackendEndpoint>,
}

/// Probe all enabled external services (intended to run on a background thread).
pub fn probe_external_services(prefs: &ServicesPreferences) -> ExternalProbeResult {
    let mut statuses = Vec::with_capacity(4);
    let mut endpoints = Vec::new();

    // 1. HeadsetControl (CLI JSON)
    if prefs.enable_headsetcontrol {
        let (st, mut eps) = headsetcontrol::probe();
        statuses.push(st);
        endpoints.append(&mut eps);
    } else {
        statuses.push(ServiceProbeStatus::new(
            BackendKind::HeadsetControl,
            false,
            ServiceState::Disabled,
            "Disabled in Settings",
        ));
    }

    // 2. OpenRGB (TCP SDK server)
    if prefs.enable_openrgb {
        let (st, mut eps) = openrgb::probe(&prefs.openrgb_host, prefs.openrgb_port);
        statuses.push(st);
        endpoints.append(&mut eps);
    } else {
        statuses.push(ServiceProbeStatus::new(
            BackendKind::OpenRgb,
            false,
            ServiceState::Disabled,
            "Disabled in Settings",
        ));
    }

    // 3. libratbag (D-Bus via busctl/gdbus)
    if prefs.enable_libratbag {
        let (st, mut eps) = dbus_services::probe_libratbag();
        statuses.push(st);
        endpoints.append(&mut eps);
    } else {
        statuses.push(ServiceProbeStatus::new(
            BackendKind::Libratbag,
            false,
            ServiceState::Disabled,
            "Disabled in Settings",
        ));
    }

    // 4. OpenRazer (D-Bus via busctl/gdbus)
    if prefs.enable_openrazer {
        let (st, mut eps) = dbus_services::probe_openrazer();
        statuses.push(st);
        endpoints.append(&mut eps);
    } else {
        statuses.push(ServiceProbeStatus::new(
            BackendKind::OpenRazer,
            false,
            ServiceState::Disabled,
            "Disabled in Settings",
        ));
    }

    ExternalProbeResult {
        statuses,
        endpoints,
    }
}
