use crate::types::{
    ColorPreset, DeviceCategory, DeviceConnectionInfo, LightingColorRange, MacroDef,
    ModuleCapabilities, Result,
};
use serde::{Deserialize, Serialize};
use serde_json::Value;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ApplyMode {
    Preview,
    Commit,
}

impl ApplyMode {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Preview => "preview",
            Self::Commit => "commit",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ControlInputSpec {
    pub id: String,
    pub label: String,
    pub svg_element_id: String,
    pub anchor_x: f64,
    pub anchor_y: f64,
    pub kind: String,
    pub programmable: bool,
    pub supports_macros: bool,
    pub physical_summary: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ActionOptionSpec {
    pub id: String,
    pub category: String,
    pub label: String,
    pub kind: String,
    pub action: String,
    pub detail: String,
    pub host_only: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ControlBindingState {
    pub control_id: String,
    pub kind: String,
    pub action: String,
    pub label: String,
}

#[derive(Debug, Clone, Default)]
pub struct ControlsDescriptor {
    pub remap_allowed: bool,
    pub policy_notice: String,
    pub inputs: Vec<ControlInputSpec>,
    pub available_actions: Vec<ActionOptionSpec>,
    pub shell_finishes: Vec<(String, String)>,
}

#[derive(Debug, Clone, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct HostInputRule {
    pub module_id: String,
    pub vid: u16,
    pub pid: u16,
    pub source_input_kind: String,
    pub source_code: u32,
    pub target_kind: String,
    pub target_action: String,
    pub allow_keyboard_remap: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LightingEffectSpec {
    pub id: String,
    pub name: String,
    pub description: String,
    pub preview_pattern: String,
    pub uses_color: bool,
    pub uses_palette: bool,
    pub uses_speed: bool,
    pub uses_brightness: bool,
    pub uses_direction: bool,
    pub uses_reactive_mask: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LightingZoneSpec {
    pub id: String,
    pub name: String,
    pub svg_zone_id: String,
}

#[derive(Debug, Clone)]
pub struct LightingDescriptor {
    pub color_range: LightingColorRange,
    pub min_brightness: i32,
    pub max_brightness: i32,
    pub min_speed: i32,
    pub max_speed: i32,
    pub supports_palette: bool,
    pub palette_variable_size: bool,
    pub default_palette_slots: usize,
    pub max_palette_slots: usize,
    pub supports_per_key: bool,
    pub miniature_svg_highlights: Vec<String>,
    pub zones: Vec<LightingZoneSpec>,
    pub effects: Vec<LightingEffectSpec>,
    pub builtin_presets: Vec<ColorPreset>,
}

impl Default for LightingDescriptor {
    fn default() -> Self {
        Self {
            color_range: LightingColorRange::default(),
            min_brightness: 0,
            max_brightness: 7,
            min_speed: 0,
            max_speed: 5,
            supports_palette: false,
            palette_variable_size: false,
            default_palette_slots: 0,
            max_palette_slots: 0,
            supports_per_key: false,
            miniature_svg_highlights: Vec::new(),
            zones: Vec::new(),
            effects: Vec::new(),
            builtin_presets: Vec::new(),
        }
    }
}

#[derive(Debug, Clone, Default)]
pub struct LightingLivePreview {
    pub quantized_hex: String,
    pub hardware_readout: String,
    pub packet_hex: String,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum PerfControlType {
    #[default]
    Slider,
    IntSpin,
    Segmented,
    Toggle,
    DpiStages,
    GamepadDeadzone,
    ResponseCurve,
    ActuationRange,
    GraphicEq,
}

impl PerfControlType {
    pub fn parse_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "dpi_stages" => Self::DpiStages,
            "segmented" => Self::Segmented,
            "toggle" => Self::Toggle,
            "int_spin" | "spin" => Self::IntSpin,
            "gamepad_deadzone" | "deadzone" => Self::GamepadDeadzone,
            "response_curve" => Self::ResponseCurve,
            "actuation_range" | "actuation" => Self::ActuationRange,
            "graphic_eq" | "eq" => Self::GraphicEq,
            _ => Self::Slider,
        }
    }
}

#[derive(Debug, Clone)]
pub struct PerfItemSpec {
    pub key: String,
    pub label: String,
    pub description: String,
    pub unit: String,
    pub control_type: PerfControlType,
    pub min_val: f64,
    pub max_val: f64,
    pub step: f64,
    pub discrete_steps: Vec<f64>,
    pub choices: Vec<(String, String)>,
    pub sub_labels: Vec<String>,
}

#[derive(Debug, Clone, Default)]
pub struct PerfSectionSpec {
    pub id: String,
    pub title: String,
    pub subtitle: String,
    pub items: Vec<PerfItemSpec>,
}

#[derive(Debug, Clone, Default)]
pub struct TelemetryFrame {
    pub active_dpi_stage: Option<i32>,
    pub reactive_input_triggered: bool,
    pub battery_percent: Option<i32>,
    pub charging: bool,
    pub axes: Vec<(String, f64)>,
    pub status_text: String,
    pub state_patch: Value,
    pub resync_from_device: bool,
}

#[derive(Debug, Clone, Default)]
pub struct MaintenanceActionSpec {
    pub id: String,
    pub label: String,
    pub description: String,
    pub destructive: bool,
    pub requires_online: bool,
}

#[derive(Debug, Clone, Default)]
pub struct DiagnosticReport {
    pub ok: bool,
    pub in_sync: bool,
    pub summary: String,
    pub divergence_items: Vec<String>,
    pub packet_log: String,
}

#[derive(Debug, Clone, Default)]
pub struct OnboardFeaturesInfo {
    pub has_onboard_memory: bool,
    pub onboard_profile_slots: i32,
    pub memory_summary: String,
    pub firmware_capabilities: Vec<String>,
}

pub trait DeviceInstance: Send {
    fn device_id(&self) -> &str;
    fn display_name(&self) -> &str;
    fn manufacturer(&self) -> &str;
    fn model_number(&self) -> &str;
    fn category(&self) -> DeviceCategory;
    fn capabilities(&self) -> &ModuleCapabilities;
    fn connection_info(&self) -> &DeviceConnectionInfo;

    fn default_state(&self) -> &Value;
    fn validate_state(&self, state: &Value) -> Result<Value>;
    fn apply_state(&mut self, state: &Value, mode: ApplyMode) -> Result<String>;
    fn dry_run_summary(&self, state: &Value) -> String;
    fn builtin_presets(&self) -> &[(String, Value)];

    // Controls facet
    fn controls_descriptor(&self) -> Option<&ControlsDescriptor> {
        None
    }
    fn read_bindings(&self, _state: &Value) -> Vec<ControlBindingState> {
        Vec::new()
    }
    fn write_binding(
        &self,
        _state: &mut Value,
        _control_id: &str,
        _binding: &ControlBindingState,
    ) -> Result<()> {
        Ok(())
    }
    fn build_host_rules(&self, _state: &Value) -> Vec<HostInputRule> {
        Vec::new()
    }

    // Lighting facet
    fn lighting_descriptor(&self) -> Option<&LightingDescriptor> {
        None
    }
    fn describe_live_color(
        &self,
        _state: &Value,
        hex_color: &str,
        _slot_index: i32,
    ) -> LightingLivePreview {
        LightingLivePreview {
            quantized_hex: hex_color.to_string(),
            hardware_readout: String::new(),
            packet_hex: String::new(),
        }
    }
    fn apply_live_lighting(&mut self, _state: &Value) -> Result<()> {
        Ok(())
    }

    // Performance facet
    fn performance_sections(&self, _state: &Value) -> Vec<PerfSectionSpec> {
        Vec::new()
    }

    // Macro firmware facet
    fn supports_onboard_macros(&self) -> bool {
        false
    }
    fn upload_macros(&mut self, _macros: &[MacroDef]) -> Result<()> {
        Ok(())
    }

    // Telemetry facet
    fn poll_telemetry(&mut self) -> Result<TelemetryFrame> {
        Ok(TelemetryFrame::default())
    }

    // Firmware & maintenance facet
    fn onboard_info(&self) -> Option<&OnboardFeaturesInfo> {
        None
    }
    fn run_diagnostics(&mut self, _local_state: &Value) -> Result<DiagnosticReport> {
        Ok(DiagnosticReport {
            ok: true,
            in_sync: true,
            summary: "No hardware diagnostics exposed".into(),
            ..Default::default()
        })
    }
    fn pull_from_device(&mut self, current_state: &Value) -> Result<(Value, Vec<String>)> {
        Ok((current_state.clone(), Vec::new()))
    }
    fn maintenance_actions(&self) -> &[MaintenanceActionSpec] {
        &[]
    }
    fn run_maintenance_action(
        &mut self,
        _action_id: &str,
        current_state: &Value,
    ) -> Result<(Value, String)> {
        Ok((current_state.clone(), String::new()))
    }
}
