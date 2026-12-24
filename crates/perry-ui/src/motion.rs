use egui::{Context, Id};

/// Official Material 3 Expressive spring physics specification (`MotionScheme.expressive()`).
///
/// Spatial springs are underdamped (organic overshoot/bounce) for movement, sizing, and shape morphs.
/// Effects springs are critically damped (`damping_ratio = 1.0`, zero bounce) for color and opacity.
#[derive(Debug, Clone, Copy)]
pub struct SpringSpec {
    pub damping_ratio: f32,
    pub stiffness: f32,
}

impl SpringSpec {
    /// Small spatial components: switches, chips, button group morphs, icon button round↔square.
    pub const FAST_SPATIAL: Self = Self {
        damping_ratio: 0.6,
        stiffness: 800.0,
    };

    /// Partial-screen spatial transitions: sheets, popovers, dialogs, nav pills, FABs.
    pub const DEFAULT_SPATIAL: Self = Self {
        damping_ratio: 0.8,
        stiffness: 380.0,
    };

    /// Full-screen spatial shifts: page transitions, hero layout expansions.
    pub const SLOW_SPATIAL: Self = Self {
        damping_ratio: 0.8,
        stiffness: 200.0,
    };

    /// Fast color/opacity state layers (hover, press).
    pub const FAST_EFFECTS: Self = Self {
        damping_ratio: 1.0,
        stiffness: 3800.0,
    };

    /// Standard fades and scrim transitions.
    pub const DEFAULT_EFFECTS: Self = Self {
        damping_ratio: 1.0,
        stiffness: 1600.0,
    };

    /// Large full-screen cross-fades.
    pub const SLOW_EFFECTS: Self = Self {
        damping_ratio: 1.0,
        stiffness: 800.0,
    };
}

#[derive(Debug, Clone, Copy)]
struct SpringState {
    value: f32,
    velocity: f32,
    last_time: f64,
}

/// Interruptible damped harmonic oscillator animated by `egui`'s frame clock.
/// Preserves momentum across mid-flight retargeting; snaps immediately when `enabled` is false.
pub fn spring_animate(
    ctx: &Context,
    id: Id,
    target: f32,
    spec: SpringSpec,
    enabled: bool,
) -> f32 {
    let now = ctx.input(|i| i.time);
    if !enabled {
        ctx.data_mut(|d| {
            d.insert_temp(
                id,
                SpringState {
                    value: target,
                    velocity: 0.0,
                    last_time: now,
                },
            );
        });
        return target;
    }
    let mut state = ctx
        .data(|d| d.get_temp::<SpringState>(id))
        .unwrap_or(SpringState {
            value: target,
            velocity: 0.0,
            last_time: now,
        });

    let dt_total = ((now - state.last_time) as f32).clamp(0.0, 0.05);
    state.last_time = now;

    // Sub-step semi-implicit Euler for unconditional stability even at `stiffness = 3800`.
    let steps = 4;
    let dt = dt_total / steps as f32;
    let k = spec.stiffness;
    let c = 2.0 * spec.damping_ratio * k.sqrt();

    if dt > 0.0 {
        for _ in 0..steps {
            let disp = state.value - target;
            let accel = -k * disp - c * state.velocity;
            state.velocity += accel * dt;
            state.value += state.velocity * dt;
        }
    }

    let settled = (state.value - target).abs() < 0.0015 && state.velocity.abs() < 0.008;
    if settled {
        state.value = target;
        state.velocity = 0.0;
    } else {
        ctx.request_repaint();
    }

    ctx.data_mut(|d| d.insert_temp(id, state));
    state.value
}

/// Convenience boolean spring (`0.0` ↔ `1.0`).
pub fn spring_bool(ctx: &Context, id: Id, on: bool, spec: SpringSpec, enabled: bool) -> f32 {
    spring_animate(ctx, id, if on { 1.0 } else { 0.0 }, spec, enabled)
}

/// Global motion-enabled flag helper read from context temp storage.
pub fn motion_enabled(ctx: &Context) -> bool {
    ctx.data(|d| d.get_temp::<bool>(Id::unique("m3_motion_enabled")))
        .unwrap_or(true)
}

pub fn set_motion_enabled(ctx: &Context, enabled: bool) {
    ctx.data_mut(|d| d.insert_temp(Id::unique("m3_motion_enabled"), enabled));
}

/// Standard M3 Expressive emphasized decelerate easing for time-based page reveals.
pub fn emphasized_decelerate(t: f32) -> f32 {
    let t = t.clamp(0.0, 1.0);
    1.0 - (1.0 - t).powi(3)
}
