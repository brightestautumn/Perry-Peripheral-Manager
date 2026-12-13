#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "perry_sdk/transport.hpp"
#include "perry_sdk/types.hpp"

namespace perry::sdk {

enum class ApplyMode {
    Preview,  // Live/volatile feedback where supported
    Commit,   // Full persistent write/commit
};

// ============================================================================
// 1. Controls Facet (Interactive Layered SVG Inputs & Contextual Panel)
// ============================================================================

struct ControlInputSpec {
    std::string id;              // Stable input id, e.g. "left_click", "dpad_up", "key_caps"
    std::string label;           // Display name, e.g. "Left Click"
    std::string svg_element_id;  // Layered SVG element/group id, e.g. "control-left_click"
    double anchor_x = 0.5;       // Normalized 0..1 fallback callout X anchor
    double anchor_y = 0.5;       // Normalized 0..1 fallback callout Y anchor
    std::string kind = "button"; // button, wheel, trigger, stick, dpad, paddle, key, dial, switch
    bool programmable = true;
    bool supports_macros = true;
    std::string physical_summary; // Informational text (especially for keyboard physical keys)
};

struct ActionOptionSpec {
    std::string id;
    std::string category;        // e.g. "Mouse", "DPI", "Lighting", "Media", "Profile", "Shortcuts"
    std::string label;
    std::string kind;            // mouse, dpi, lighting, profile, media, keyboard, macro, disabled
    std::string action;
    std::string detail;
    bool host_only = false;
};

struct ControlBindingState {
    std::string control_id;
    std::string kind;
    std::string action;
    std::string label;
};

struct ControlsDescriptor {
    bool remap_allowed = true;    // MUST be false for keyboards (keyd handles keyboard remaps)
    std::string policy_notice;    // Optional banner (e.g. keyd boundary notice for keyboards)
    std::vector<ControlInputSpec> inputs;
    std::vector<ActionOptionSpec> available_actions;
    std::vector<std::pair<std::string, std::string>> shell_finishes;  // Optional ID -> Display name (e.g. "white" -> "White")
};

struct HostInputRule {
    std::string module_id;
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::string source_input_kind;  // e.g. "mouse_button", "gamepad_button" (never keyboard remap!)
    std::uint32_t source_code = 0;  // Linux evdev key/btn code
    std::string target_kind;        // keyboard, media, mouse, macro, precision, scroll_speed, disabled
    std::string target_action;
};

class IControlMapperFacet {
public:
    virtual ~IControlMapperFacet() = default;

    virtual ControlsDescriptor controls_descriptor() const = 0;
    virtual std::vector<ControlBindingState> read_bindings(const nlohmann::json& state) const = 0;
    virtual void write_binding(nlohmann::json& state,
                               const std::string& control_id,
                               const ControlBindingState& binding) const = 0;

    /// Export host-daemon rules for inputs not handled purely in device firmware.
    virtual std::vector<HostInputRule> build_host_rules(const nlohmann::json& state) const = 0;
};

// ============================================================================
// 2. Lighting Facet (Color Wheel + Custom Hardware Color Entries)
// ============================================================================

struct LightingEffectSpec {
    std::string id;
    std::string name;
    std::string description;
    std::string preview_pattern = "static";  // static, breathing, wave, neon, reactive, off, custom
    bool uses_color = true;
    bool uses_palette = false;
    bool uses_speed = true;
    bool uses_brightness = true;
    bool uses_direction = false;
    bool uses_reactive_mask = false;
};

struct LightingZoneSpec {
    std::string id;
    std::string name;
    std::string svg_zone_id;  // Optional <g id="led-...">
};

struct LightingDescriptor {
    LightingColorRange color_range;
    int min_brightness = 0;
    int max_brightness = 7;
    int min_speed = 0;
    int max_speed = 5;
    bool supports_palette = false;
    bool palette_variable_size = false;
    int default_palette_slots = 0;
    int max_palette_slots = 0;
    bool supports_per_key = false;
    std::vector<std::string> miniature_svg_highlights;  // e.g. ["control-dpi_cycle"] for mouse preview
    std::vector<LightingZoneSpec> zones;
    std::vector<LightingEffectSpec> effects;
    std::vector<ColorPreset> builtin_presets;
};

struct LightingLivePreview {
    std::string quantized_hex;
    std::string hardware_readout;
    std::string packet_hex;
};

class ILightingFacet {
public:
    virtual ~ILightingFacet() = default;

    virtual LightingDescriptor lighting_descriptor() const = 0;

    /// Quantize/translate a UI color + slot into what the hardware actually takes.
    virtual LightingLivePreview describe_live_color(const nlohmann::json& state,
                                                    const std::string& hex_color,
                                                    int slot_index = 0) const = 0;

    /// Push instantaneous volatile lighting preview when hardware supports it.
    virtual void apply_live_lighting(const nlohmann::json& state) = 0;
};

// ============================================================================
// 3. Performance Facet (Schema + Rich Visual Controls)
// ============================================================================

enum class PerfControlType {
    Slider,
    IntSpin,
    Segmented,
    Toggle,
    DpiStages,       // Interactive stage strip + step calibration + stage colors
    GamepadDeadzone, // Circular deadzone/outer-threshold visualizer + X/Y sliders
    ResponseCurve,   // Piecewise sensitivity curve editor
    ActuationRange,  // Keyboard hall-effect actuation / rapid-trigger depth visual
    GraphicEq,       // Headset multi-band equalizer bars
};

struct PerfItemSpec {
    std::string key;           // JSON pointer/key inside module state (dot path ok)
    std::string label;
    std::string description;
    std::string unit;
    PerfControlType type = PerfControlType::Slider;
    double min_val = 0.0;
    double max_val = 100.0;
    double step = 1.0;
    std::vector<double> discrete_steps;  // e.g. sensor DPI tables or polling rates
    std::vector<std::pair<std::string, std::string>> choices;  // id -> display label
    std::vector<std::string> sub_labels;  // e.g. EQ bands ["64Hz", "250Hz", ...] or DPI stage hex keys
};

struct PerfSectionSpec {
    std::string id;
    std::string title;
    std::string subtitle;
    std::vector<PerfItemSpec> items;
};

class IPerformanceFacet {
public:
    virtual ~IPerformanceFacet() = default;
    virtual std::vector<PerfSectionSpec> performance_sections(const nlohmann::json& state) const = 0;
};

// ============================================================================
// 4. Macros Firmware Facet (Optional Onboard Firmware Macro Storage)
// ============================================================================

class IMacroFirmwareFacet {
public:
    virtual ~IMacroFirmwareFacet() = default;

    virtual int max_onboard_macros() const = 0;
    virtual int max_events_per_macro() const = 0;
    virtual void upload_macros(const std::vector<MacroDef>& macros) = 0;
};

// ============================================================================
// 5. Telemetry Facet (Live Hardware Monitoring)
// ============================================================================

struct TelemetryFrame {
    std::optional<int> active_dpi_stage;
    bool reactive_input_triggered = false;
    std::optional<int> battery_percent;
    bool charging = false;
    std::vector<std::pair<std::string, double>> axes;  // e.g. {"lx", 0.12}, {"l2", 0.85}
    std::string status_text;
};

class ITelemetryFacet {
public:
    virtual ~ITelemetryFacet() = default;
    virtual TelemetryFrame poll_telemetry() = 0;
};

// ============================================================================
// 6. Device Maintenance & Onboard Firmware Facet
// ============================================================================

struct MaintenanceActionSpec {
    std::string id;
    std::string label;
    std::string description;
    bool destructive = false;
    bool requires_online = false;
};

struct DiagnosticReport {
    bool ok = true;
    bool in_sync = true;
    std::string summary;
    std::vector<std::string> divergence_items;
    std::string packet_log;
};

struct OnboardFeaturesInfo {
    bool has_onboard_memory = false;
    int onboard_profile_slots = 0;
    std::string memory_summary;
    std::vector<std::string> firmware_capabilities;
};

class IFirmwareFacet {
public:
    virtual ~IFirmwareFacet() = default;

    virtual OnboardFeaturesInfo onboard_info() const = 0;
    virtual DiagnosticReport run_diagnostics(const nlohmann::json& local_state) = 0;
    virtual nlohmann::json pull_from_device(const nlohmann::json& current_state,
                                            std::vector<std::string>& out_notes) = 0;
    virtual std::vector<MaintenanceActionSpec> maintenance_actions() const = 0;
    virtual std::string run_maintenance_action(const std::string& action_id,
                                               const nlohmann::json& current_state,
                                               nlohmann::json& out_updated_state) = 0;
};

// ============================================================================
// 7. Core Device Instance & Peripheral Module Entry Point
// ============================================================================

class IDeviceInstance {
public:
    virtual ~IDeviceInstance() = default;

    virtual std::string device_id() const = 0;
    virtual std::string display_name() const = 0;
    virtual std::string manufacturer() const = 0;
    virtual std::string model_number() const = 0;
    virtual DeviceCategory category() const = 0;
    virtual ModuleCapabilities capabilities() const = 0;
    virtual DeviceConnectionInfo connection_info() const = 0;

    /// Always-required configuration contract using opaque module JSON state.
    virtual nlohmann::json default_state() const = 0;
    virtual nlohmann::json validate_state(const nlohmann::json& state) const = 0;
    virtual std::string apply_state(const nlohmann::json& state, ApplyMode mode) = 0;
    virtual std::string dry_run_summary(const nlohmann::json& state) const = 0;

    /// Presets provided by this device module (id -> {name, description, state})
    virtual std::vector<std::pair<std::string, nlohmann::json>> builtin_presets() const {
        return {};
    }

    /// Optional typed facet accessors (nullptr if unsupported by this hardware).
    virtual IControlMapperFacet* controls_facet() { return nullptr; }
    virtual const IControlMapperFacet* controls_facet() const { return nullptr; }

    virtual ILightingFacet* lighting_facet() { return nullptr; }
    virtual const ILightingFacet* lighting_facet() const { return nullptr; }

    virtual IPerformanceFacet* performance_facet() { return nullptr; }
    virtual const IPerformanceFacet* performance_facet() const { return nullptr; }

    virtual IMacroFirmwareFacet* macro_firmware_facet() { return nullptr; }
    virtual const IMacroFirmwareFacet* macro_firmware_facet() const { return nullptr; }

    virtual ITelemetryFacet* telemetry_facet() { return nullptr; }
    virtual const ITelemetryFacet* telemetry_facet() const { return nullptr; }

    virtual IFirmwareFacet* firmware_facet() { return nullptr; }
    virtual const IFirmwareFacet* firmware_facet() const { return nullptr; }
};

class IPeripheralModule {
public:
    virtual ~IPeripheralModule() = default;

    virtual std::string module_id() const = 0;
    virtual std::string sdk_abi() const = 0;

    virtual std::unique_ptr<IDeviceInstance> create_device(
        std::unique_ptr<IHidTransport> transport) = 0;

    virtual std::unique_ptr<IDeviceInstance> create_simulated_device() = 0;
};

struct ModuleAbiHeader {
    int sdk_abi_major = kSdkAbiMajor;
    int sdk_abi_minor = kSdkAbiMinor;
    const char* sdk_abi_string = "1.0";
};

}  // namespace perry::sdk

// Required C-ABI exports implemented once in every module via PERRY_DECLARE_MODULE.
extern "C" {
using PerryModuleAbiFn = perry::sdk::ModuleAbiHeader (*)();
using PerryCreateModuleFn = perry::sdk::IPeripheralModule* (*)();
using PerryDestroyModuleFn = void (*)(perry::sdk::IPeripheralModule*);
}

#define PERRY_DECLARE_MODULE(ModuleClass)                                      \
    extern "C" {                                                               \
    perry::sdk::ModuleAbiHeader perry_module_abi() {                           \
        return perry::sdk::ModuleAbiHeader{};                                  \
    }                                                                          \
    perry::sdk::IPeripheralModule* perry_create_module() {                     \
        return new ModuleClass();                                              \
    }                                                                          \
    void perry_destroy_module(perry::sdk::IPeripheralModule* ptr) {            \
        delete ptr;                                                            \
    }                                                                          \
    }
