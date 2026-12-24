use perry_sdk::input_codes::{parse_keyboard_action, resolve_input_code};
use perry_sdk::input_rules::{HostRuleSet, default_host_rules_path, load_host_rules};
use perry_sdk::types::MacroDef;
use std::collections::HashMap;
use std::ffi::CString;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, SystemTime};

const EV_SYN: u16 = 0x00;
const EV_KEY: u16 = 0x01;
const EV_REL: u16 = 0x02;
const SYN_REPORT: u16 = 0x00;
const REL_X: u16 = 0x00;
const REL_Y: u16 = 0x01;
const REL_HWHEEL: u16 = 0x06;
const REL_WHEEL: u16 = 0x08;
const REL_WHEEL_HI_RES: u16 = 0x0B;
const REL_HWHEEL_HI_RES: u16 = 0x0C;
const BUS_I8042: u16 = 0x11;
const BUS_VIRTUAL: u16 = 0x06;

const BTN_LEFT: u16 = 0x110;
const BTN_RIGHT: u16 = 0x111;
const BTN_MIDDLE: u16 = 0x112;
const BTN_SIDE: u16 = 0x113;
const BTN_EXTRA: u16 = 0x114;
const BTN_FORWARD: u16 = 0x115;
const BTN_BACK: u16 = 0x116;
const BTN_TASK: u16 = 0x117;
const BTN_SOUTH: u16 = 0x130;
const BTN_THUMBR: u16 = 0x13e;

// Linux ioctl constants (x86_64/arm64 standard encoding)
const fn iow(ty: u8, nr: u8, size: usize) -> libc::c_ulong {
    ((1u64 << 30) | ((size as u64) << 16) | ((ty as u64) << 8) | (nr as u64)) as libc::c_ulong
}
const fn ior(ty: u8, nr: u8, size: usize) -> libc::c_ulong {
    ((2u64 << 30) | ((size as u64) << 16) | ((ty as u64) << 8) | (nr as u64)) as libc::c_ulong
}
const fn io(ty: u8, nr: u8) -> libc::c_ulong {
    (((ty as u64) << 8) | (nr as u64)) as libc::c_ulong
}

const UI_DEV_CREATE: libc::c_ulong = io(b'U', 1);
const UI_DEV_DESTROY: libc::c_ulong = io(b'U', 2);
const UI_DEV_SETUP: libc::c_ulong = iow(b'U', 3, std::mem::size_of::<UinputSetup>());
const UI_SET_EVBIT: libc::c_ulong = iow(b'U', 100, std::mem::size_of::<libc::c_int>());
const UI_SET_KEYBIT: libc::c_ulong = iow(b'U', 101, std::mem::size_of::<libc::c_int>());
const UI_SET_RELBIT: libc::c_ulong = iow(b'U', 102, std::mem::size_of::<libc::c_int>());

const EVIOCGID: libc::c_ulong = ior(b'E', 0x02, std::mem::size_of::<InputId>());

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct InputId {
    bustype: u16,
    vendor: u16,
    product: u16,
    version: u16,
}

#[repr(C)]
struct UinputSetup {
    id: InputId,
    name: [libc::c_char; 80],
    ff_effects_max: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct InputEvent {
    time: libc::timeval,
    ev_type: u16,
    code: u16,
    value: i32,
}

static STOP: AtomicBool = AtomicBool::new(false);
static RELOAD: AtomicBool = AtomicBool::new(false);

extern "C" fn handle_stop(_: libc::c_int) {
    STOP.store(true, Ordering::SeqCst);
}
extern "C" fn handle_reload(_: libc::c_int) {
    RELOAD.store(true, Ordering::SeqCst);
}

struct UinputDevice {
    fd: Mutex<OwnedFd>,
}

impl UinputDevice {
    fn open() -> Result<Self, String> {
        let path = CString::new("/dev/uinput").map_err(|e| format!("invalid path: {e}"))?;
        // SAFETY: `path` is a valid NUL-terminated string living across the syscall.
        let raw = unsafe {
            libc::open(
                path.as_ptr(),
                libc::O_WRONLY | libc::O_NONBLOCK | libc::O_CLOEXEC,
            )
        };
        if raw < 0 {
            let err = std::io::Error::last_os_error();
            let hint = match err.raw_os_error() {
                Some(libc::ENODEV) => " (uinput kernel module not loaded — reboot if kernel was updated, or run `sudo modprobe uinput`)",
                Some(libc::EACCES) | Some(libc::EPERM) => " (check uinput permissions/udev ACLs)",
                _ => "",
            };
            return Err(format!("open /dev/uinput failed: {err}{hint}"));
        }
        // SAFETY: `raw` is a newly opened, uniquely owned file descriptor.
        let owned = unsafe { OwnedFd::from_raw_fd(raw) };
        let fd = owned.as_raw_fd();

        // Check ioctl setup errors so incomplete virtual devices fail loudly.
        let set_bit = |req: libc::c_ulong, bit: libc::c_int, label: &str| -> Result<(), String> {
            // SAFETY: `fd` is open and valid; `req` expects a single `c_int` capability bit.
            if unsafe { libc::ioctl(fd, req, bit) } < 0 {
                return Err(format!(
                    "ioctl({label}, {bit}) failed: {}",
                    std::io::Error::last_os_error()
                ));
            }
            Ok(())
        };

        set_bit(UI_SET_EVBIT, EV_KEY as libc::c_int, "UI_SET_EVBIT")?;
        set_bit(UI_SET_EVBIT, EV_REL as libc::c_int, "UI_SET_EVBIT")?;
        set_bit(UI_SET_EVBIT, EV_SYN as libc::c_int, "UI_SET_EVBIT")?;

        for btn in [
            BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA, BTN_FORWARD, BTN_BACK, BTN_TASK,
        ] {
            set_bit(UI_SET_KEYBIT, btn as libc::c_int, "UI_SET_KEYBIT")?;
        }
        for g in BTN_SOUTH..=BTN_THUMBR {
            set_bit(UI_SET_KEYBIT, g as libc::c_int, "UI_SET_KEYBIT")?;
        }
        for k in 1..=248 {
            set_bit(UI_SET_KEYBIT, k as libc::c_int, "UI_SET_KEYBIT")?;
        }
        for rel in [REL_X, REL_Y, REL_HWHEEL, REL_WHEEL, REL_WHEEL_HI_RES, REL_HWHEEL_HI_RES] {
            set_bit(UI_SET_RELBIT, rel as libc::c_int, "UI_SET_RELBIT")?;
        }

        let mut setup = UinputSetup {
            id: InputId {
                bustype: BUS_VIRTUAL,
                vendor: 0x1D6B,
                product: 0x0104,
                version: 1,
            },
            name: [0; 80],
            ff_effects_max: 0,
        };
        let label = b"Perry Virtual Input Injector";
        for (i, &b) in label.iter().enumerate() {
            setup.name[i] = b as libc::c_char;
        }
        // SAFETY: `fd` is open and valid; `setup` is an initialized `#[repr(C)]` `UinputSetup`.
        if unsafe { libc::ioctl(fd, UI_DEV_SETUP, &setup) } < 0 {
            return Err(format!(
                "ioctl(UI_DEV_SETUP) failed: {}",
                std::io::Error::last_os_error()
            ));
        }
        // SAFETY: `fd` is open and `UI_DEV_SETUP` succeeded immediately prior.
        if unsafe { libc::ioctl(fd, UI_DEV_CREATE) } < 0 {
            return Err(format!(
                "ioctl(UI_DEV_CREATE) failed: {}",
                std::io::Error::last_os_error()
            ));
        }
        Ok(Self {
            fd: Mutex::new(owned),
        })
    }

    fn emit_pair(&self, ev_type: u16, code: u16, value: i32) {
        self.emit_batch(&[(ev_type, code, value)]);
    }

    fn emit_batch(&self, events: &[(u16, u16, i32)]) {
        let guard = self.fd.lock().unwrap_or_else(|e| e.into_inner());
        let fd = guard.as_raw_fd();
        for &(ev_type, code, value) in events {
            let ev = InputEvent {
                time: libc::timeval {
                    tv_sec: 0,
                    tv_usec: 0,
                },
                ev_type,
                code,
                value,
            };
            // SAFETY: `fd` is held open by `guard`; `ev` is an initialized `#[repr(C)]` stack value.
            unsafe {
                let _ = libc::write(
                    fd,
                    (&ev as *const InputEvent).cast::<libc::c_void>(),
                    std::mem::size_of::<InputEvent>(),
                );
            }
        }
        let syn = InputEvent {
            time: libc::timeval {
                tv_sec: 0,
                tv_usec: 0,
            },
            ev_type: EV_SYN,
            code: SYN_REPORT,
            value: 0,
        };
        // SAFETY: `fd` is held open by `guard`; `syn` is an initialized `#[repr(C)]` stack value.
        unsafe {
            let _ = libc::write(
                fd,
                (&syn as *const InputEvent).cast::<libc::c_void>(),
                std::mem::size_of::<InputEvent>(),
            );
        }
    }
}

impl Drop for UinputDevice {
    fn drop(&mut self) {
        let guard = self.fd.lock().unwrap_or_else(|e| e.into_inner());
        // SAFETY: Destroys the virtual device before `OwnedFd` closes the descriptor.
        unsafe {
            let _ = libc::ioctl(guard.as_raw_fd(), UI_DEV_DESTROY);
        }
    }
}

struct ActiveMacro {
    cancel: Arc<AtomicBool>,
    handle: JoinHandle<()>,
}

fn run_macro_once(uinput: &UinputDevice, macro_def: &MacroDef, cancel: &AtomicBool) {
    for step in &macro_def.events {
        if STOP.load(Ordering::SeqCst) || cancel.load(Ordering::SeqCst) {
            break;
        }
        if step.kind == "delay" {
            sleep_interruptible(step.delay_ms.max(0) as u64, cancel);
            continue;
        }
        if step.kind == "wheel" {
            if let Ok(delta) = step.value.trim().parse::<i32>() {
                if delta != 0 {
                    uinput.emit_pair(EV_REL, REL_WHEEL, delta);
                }
            }
        } else if let Some(code) = resolve_input_code(&step.value) {
            let val = if step.kind == "key_down" || step.kind == "mouse_down" {
                1
            } else {
                0
            };
            uinput.emit_pair(EV_KEY, code as u16, val);
        }
        if step.delay_ms > 0 {
            sleep_interruptible(step.delay_ms as u64, cancel);
        }
    }
}

fn sleep_interruptible(ms: u64, cancel: &AtomicBool) {
    let mut rem = ms;
    while rem > 0 {
        if STOP.load(Ordering::SeqCst) || cancel.load(Ordering::SeqCst) {
            return;
        }
        let step = rem.min(10);
        thread::sleep(Duration::from_millis(step));
        rem -= step;
    }
}

fn reap_finished_macros(active: &mut HashMap<(u16, u16, u32), ActiveMacro>) {
    active.retain(|_, m| !m.handle.is_finished());
}

fn spawn_macro(
    uinput: &Arc<UinputDevice>,
    macro_def: MacroDef,
    key: (u16, u16, u32),
    active: &mut HashMap<(u16, u16, u32), ActiveMacro>,
) {
    reap_finished_macros(active);
    let cancel = Arc::new(AtomicBool::new(false));
    if let Some(prev) = active.remove(&key) {
        prev.cancel.store(true, Ordering::SeqCst);
        let _ = prev.handle.join();
    }
    let repeat_mode = macro_def.repeat.clone();
    let dev = Arc::clone(uinput);
    let cancel_thread = Arc::clone(&cancel);
    let handle = thread::spawn(move || {
        match repeat_mode.as_str() {
            "hold" | "toggle" => {
                while !STOP.load(Ordering::SeqCst) && !cancel_thread.load(Ordering::SeqCst) {
                    run_macro_once(&dev, &macro_def, &cancel_thread);
                    if macro_def.events.iter().all(|e| e.delay_ms <= 0) {
                        sleep_interruptible(12, &cancel_thread);
                    }
                }
            }
            "count" => {
                let n = macro_def.repeat_count.max(1);
                for _ in 0..n {
                    if STOP.load(Ordering::SeqCst) || cancel_thread.load(Ordering::SeqCst) {
                        break;
                    }
                    run_macro_once(&dev, &macro_def, &cancel_thread);
                }
            }
            _ => run_macro_once(&dev, &macro_def, &cancel_thread),
        }
    });
    active.insert(key, ActiveMacro { cancel, handle });
}

fn stop_all_macros(active: &mut HashMap<(u16, u16, u32), ActiveMacro>) {
    for (_, m) in active.drain() {
        m.cancel.store(true, Ordering::SeqCst);
        let _ = m.handle.join();
    }
}

fn dispatch_rule(
    uinput: &Arc<UinputDevice>,
    key: (u16, u16, u32),
    target_kind: &str,
    target_action: &str,
    macros: &[MacroDef],
    pressed: bool,
    active_macros: &mut HashMap<(u16, u16, u32), ActiveMacro>,
) {
    match target_kind {
        "keyboard" | "media" => {
            if let Some(parsed) = parse_keyboard_action(target_action) {
                if parsed.is_sequence {
                    if pressed {
                        for code in parsed.codes {
                            uinput.emit_pair(EV_KEY, code as u16, 1);
                            uinput.emit_pair(EV_KEY, code as u16, 0);
                        }
                    }
                } else {
                    let batch: Vec<(u16, u16, i32)> = if pressed {
                        parsed.codes.iter().map(|&c| (EV_KEY, c as u16, 1)).collect()
                    } else {
                        parsed
                            .codes
                            .iter()
                            .rev()
                            .map(|&c| (EV_KEY, c as u16, 0))
                            .collect()
                    };
                    uinput.emit_batch(&batch);
                }
            } else if let Some(code) = resolve_input_code(target_action) {
                uinput.emit_pair(EV_KEY, code as u16, if pressed { 1 } else { 0 });
            }
        }
        "macro" => {
            let Some(m) = macros
                .iter()
                .find(|m| m.id == target_action || m.name == target_action)
                .cloned()
            else {
                return;
            };
            if pressed {
                if m.repeat == "toggle" {
                    if let Some(prev) = active_macros.remove(&key) {
                        if !prev.handle.is_finished() {
                            prev.cancel.store(true, Ordering::SeqCst);
                            let _ = prev.handle.join();
                            return;
                        }
                        let _ = prev.handle.join();
                    }
                }
                spawn_macro(uinput, m, key, active_macros);
            } else if m.repeat == "hold" {
                if let Some(prev) = active_macros.remove(&key) {
                    prev.cancel.store(true, Ordering::SeqCst);
                    let _ = prev.handle.join();
                }
            }
        }
        _ => {}
    }
}

struct OpenInput {
    fd: OwnedFd,
    vid: u16,
    pid: u16,
}

fn open_matching_evdev(rules: &HostRuleSet) -> Vec<OpenInput> {
    let mut out = Vec::new();
    let Ok(rd) = std::fs::read_dir(Path::new("/dev/input")) else {
        return out;
    };
    for ent in rd.flatten() {
        let name = ent.file_name();
        let Some(name_s) = name.to_str() else {
            continue;
        };
        if !name_s.starts_with("event") {
            continue;
        }
        let path_str = ent.path().to_string_lossy().to_string();
        let Ok(cpath) = CString::new(path_str) else {
            continue;
        };
        // SAFETY: `cpath` is a valid NUL-terminated string living across the syscall.
        let raw = unsafe {
            libc::open(
                cpath.as_ptr(),
                libc::O_RDONLY | libc::O_NONBLOCK | libc::O_CLOEXEC,
            )
        };
        if raw < 0 {
            continue;
        }
        // SAFETY: `raw` is a newly opened, uniquely owned file descriptor.
        let fd = unsafe { OwnedFd::from_raw_fd(raw) };
        let mut id = InputId::default();
        // SAFETY: `fd` is valid and open; `id` is an initialized `#[repr(C)]` `InputId`.
        if unsafe { libc::ioctl(fd.as_raw_fd(), EVIOCGID, &mut id) } < 0
            || id.bustype == BUS_I8042
            || id.bustype == BUS_VIRTUAL
        {
            continue;
        }
        if rules
            .rules
            .iter()
            .any(|r| r.vid == id.vendor && r.pid == id.product)
        {
            out.push(OpenInput {
                fd,
                vid: id.vendor,
                pid: id.product,
            });
        }
    }
    out
}

fn rules_mtime(path: &Path) -> Option<SystemTime> {
    std::fs::metadata(path).ok().and_then(|m| m.modified().ok())
}

fn main() {
    // SAFETY: Signal handlers only perform atomic `Bool::store`, which is async-signal-safe.
    unsafe {
        libc::signal(libc::SIGTERM, handle_stop as *const () as usize);
        libc::signal(libc::SIGINT, handle_stop as *const () as usize);
        libc::signal(libc::SIGHUP, handle_reload as *const () as usize);
    }

    let uinput = match UinputDevice::open() {
        Ok(dev) => Arc::new(dev),
        Err(msg) => {
            eprintln!("perry-inputd: {msg}");
            std::process::exit(1);
        }
    };

    let rules_path = default_host_rules_path();
    let mut last_mtime = rules_mtime(&rules_path);
    let mut rules = load_host_rules(Some(&rules_path)).unwrap_or_default();
    let mut inputs = open_matching_evdev(&rules);
    let mut active_macros: HashMap<(u16, u16, u32), ActiveMacro> = HashMap::new();
    eprintln!(
        "perry-inputd: active with {} host rule(s), {} macro(s), {} matched evdev node(s)",
        rules.rules.len(),
        rules.macros.len(),
        inputs.len()
    );

    let ev_sz = std::mem::size_of::<InputEvent>();
    while !STOP.load(Ordering::SeqCst) {
        reap_finished_macros(&mut active_macros);
        let cur_mtime = rules_mtime(&rules_path);
        if RELOAD.swap(false, Ordering::SeqCst) || cur_mtime != last_mtime {
            last_mtime = cur_mtime;
            stop_all_macros(&mut active_macros);
            rules = load_host_rules(Some(&rules_path)).unwrap_or_default();
            inputs = open_matching_evdev(&rules);
            eprintln!(
                "perry-inputd: reloaded ({} rule(s), {} macro(s), {} evdev node(s))",
                rules.rules.len(),
                rules.macros.len(),
                inputs.len()
            );
        }

        if inputs.is_empty() {
            thread::sleep(Duration::from_millis(500));
            inputs = open_matching_evdev(&rules);
            continue;
        }

        let mut pfds: Vec<libc::pollfd> = inputs
            .iter()
            .map(|d| libc::pollfd {
                fd: d.fd.as_raw_fd(),
                events: libc::POLLIN,
                revents: 0,
            })
            .collect();
        // SAFETY: `pfds` is an initialized contiguous slice of `libc::pollfd`.
        let rc = unsafe { libc::poll(pfds.as_mut_ptr(), pfds.len() as libc::nfds_t, 500) };
        if rc <= 0 {
            continue;
        }

        let mut need_reopen = false;
        for (idx, pfd) in pfds.iter().enumerate() {
            if (pfd.revents & (libc::POLLERR | libc::POLLHUP | libc::POLLNVAL)) != 0 {
                need_reopen = true;
                continue;
            }
            if (pfd.revents & libc::POLLIN) == 0 {
                continue;
            }
            let dev = &inputs[idx];
            loop {
                let mut ev = InputEvent {
                    time: libc::timeval {
                        tv_sec: 0,
                        tv_usec: 0,
                    },
                    ev_type: 0,
                    code: 0,
                    value: 0,
                };
                // SAFETY: `dev.fd` is open; `ev` is an initialized stack struct sized `ev_sz`.
                let n = unsafe {
                    libc::read(
                        dev.fd.as_raw_fd(),
                        (&mut ev as *mut InputEvent).cast::<libc::c_void>(),
                        ev_sz,
                    )
                };
                if n != ev_sz as isize {
                    break;
                }
                if ev.ev_type != EV_KEY || (ev.value != 0 && ev.value != 1) {
                    continue;
                }
                let pressed = ev.value == 1;
                for r in &rules.rules {
                    if r.vid == dev.vid && r.pid == dev.pid && r.source_code == ev.code as u32 {
                        let key = (dev.vid, dev.pid, ev.code as u32);
                        dispatch_rule(
                            &uinput,
                            key,
                            &r.target_kind,
                            &r.target_action,
                            &rules.macros,
                            pressed,
                            &mut active_macros,
                        );
                    }
                }
            }
        }
        if need_reopen {
            inputs = open_matching_evdev(&rules);
        }
    }

    stop_all_macros(&mut active_macros);
    // `inputs` and `uinput` drop here, destroying the virtual device before closing its FD.
}
