use crate::types::{PerryError, Result, UsbMatchRule};
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::os::unix::io::RawFd;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Maximum Linux `_IOC_SIZEBITS` (14-bit) HID ioctl payload length.
pub const MAX_HID_IOCTL_SIZE: usize = (1 << 14) - 1;

pub fn hidiocsfeature_checked(len: usize) -> Result<libc::c_ulong> {
    if len == 0 || len > MAX_HID_IOCTL_SIZE {
        return Err(PerryError::Transport(format!(
            "Invalid HID feature report size {len} (expected 1..={MAX_HID_IOCTL_SIZE})"
        )));
    }
    Ok(((3u64 << 30) | ((len as u64) << 16) | ((b'H' as u64) << 8) | 0x06) as libc::c_ulong)
}

pub fn hidiocgfeature_checked(len: usize) -> Result<libc::c_ulong> {
    if len == 0 || len > MAX_HID_IOCTL_SIZE {
        return Err(PerryError::Transport(format!(
            "Invalid HID feature report size {len} (expected 1..={MAX_HID_IOCTL_SIZE})"
        )));
    }
    Ok(((3u64 << 30) | ((len as u64) << 16) | ((b'H' as u64) << 8) | 0x07) as libc::c_ulong)
}

#[derive(Debug, Clone, Default)]
pub struct DiscoveredHidDevice {
    pub path: String,
    pub vid: u16,
    pub pid: u16,
    pub usage_page: u16,
    pub usage: u16,
    pub usage_pages: Vec<u16>,
    pub usages: Vec<u16>,
    pub interface_num: i32,
    pub manufacturer: String,
    pub product: String,
    pub serial: String,
    pub simulated: bool,
}

impl DiscoveredHidDevice {
    pub fn matches(&self, rule: &UsbMatchRule) -> bool {
        if rule.bus != "hid" && rule.bus != "usb" {
            return false;
        }
        if rule.vid != self.vid || rule.pid != self.pid {
            return false;
        }
        if let Some(up) = rule.usage_page {
            if !self.usage_pages.is_empty() {
                if !self.usage_pages.contains(&up) {
                    return false;
                }
            } else if self.usage_page == 0 || self.usage_page != up {
                return false;
            }
        }
        if let Some(u) = rule.usage {
            if !self.usages.is_empty() {
                if !self.usages.contains(&u) {
                    return false;
                }
            } else if self.usage == 0 || self.usage != u {
                return false;
            }
        }
        if let Some(iface) = rule.interface_num {
            if self.interface_num < 0 || self.interface_num != iface {
                return false;
            }
        }
        true
    }

    pub fn matches_any(&self, rules: &[UsbMatchRule]) -> bool {
        rules.iter().any(|r| self.matches(r))
    }
}

pub fn has_nonzero_input_payload(data: &[u8]) -> bool {
    if data.is_empty() {
        return false;
    }
    let start = if data.len() > 1 { 1 } else { 0 };
    data[start..].iter().any(|&b| b != 0)
}

pub fn parse_descriptor_usage(desc: &[u8]) -> (u16, u16, Vec<u16>, Vec<u16>) {
    let mut usage_page = 0u16;
    let mut usage = 0u16;
    let mut usage_pages = Vec::new();
    let mut usages = Vec::new();

    let mut i = 0usize;
    while i < desc.len() {
        let b = desc[i];
        if b == 0xFE {
            if i + 2 >= desc.len() {
                break;
            }
            let len = desc[i + 1] as usize;
            if len > desc.len() - (i + 3) {
                break;
            }
            i += 3 + len;
            continue;
        }
        let size_code = b & 0x03;
        let len = if size_code == 3 { 4 } else { size_code as usize };
        let tag = b & 0xFC;
        if len > desc.len() - (i + 1) {
            break;
        }
        let mut val = 0u32;
        for k in 0..len {
            val |= (desc[i + 1 + k] as u32) << (8 * k);
        }
        if tag == 0x04 {
            let up = (val & 0xFFFF) as u16;
            if !usage_pages.contains(&up) {
                usage_pages.push(up);
            }
            if usage_page == 0 || (up >= 0xFF00 && usage_page < 0xFF00) {
                usage_page = up;
            }
        } else if tag == 0x08 {
            let us = (val & 0xFFFF) as u16;
            if !usages.contains(&us) {
                usages.push(us);
            }
            if usage == 0 {
                usage = us;
            }
        }
        i += 1 + len;
    }
    (usage_page, usage, usage_pages, usages)
}

pub fn format_packet_hex(packet: &[u8]) -> String {
    packet
        .iter()
        .map(|b| format!("{b:02x}"))
        .collect::<Vec<_>>()
        .join(" ")
}

pub trait HidTransport: Send + Sync {
    fn info(&self) -> &DiscoveredHidDevice;
    fn is_simulated(&self) -> bool;
    fn close(&self);
    fn send_feature_report(&self, report: &[u8]) -> Result<()>;
    fn get_feature_report(&self, report_id: u8, length: usize) -> Result<Vec<u8>>;
    fn write_output_report(&self, report: &[u8]) -> Result<()>;
    fn read_input_report(&self, timeout_ms: i32) -> Result<Vec<u8>>;
    fn poll_input_activity(&self) -> Result<bool>;
}

pub type FeatureHandler = Arc<dyn Fn(&[u8]) + Send + Sync>;
pub type GetFeatureHandler = Arc<dyn Fn(u8, usize) -> Vec<u8> + Send + Sync>;

struct SimInner {
    on_send: Option<FeatureHandler>,
    on_get: Option<GetFeatureHandler>,
    sent_features: Vec<Vec<u8>>,
    sent_outputs: Vec<Vec<u8>>,
    queued_inputs: Vec<Vec<u8>>,
}

pub struct SimulatedHidTransport {
    info: DiscoveredHidDevice,
    inner: Mutex<SimInner>,
}

impl SimulatedHidTransport {
    pub fn new(mut info: DiscoveredHidDevice) -> Self {
        info.simulated = true;
        Self {
            info,
            inner: Mutex::new(SimInner {
                on_send: None,
                on_get: None,
                sent_features: Vec::new(),
                sent_outputs: Vec::new(),
                queued_inputs: Vec::new(),
            }),
        }
    }

    pub fn set_feature_handler(&self, f: FeatureHandler) {
        self.inner.lock().unwrap().on_send = Some(f);
    }

    pub fn set_get_feature_handler(&self, f: GetFeatureHandler) {
        self.inner.lock().unwrap().on_get = Some(f);
    }

    pub fn enqueue_input_report(&self, report: Vec<u8>) {
        self.inner.lock().unwrap().queued_inputs.push(report);
    }

    pub fn sent_feature_reports(&self) -> Vec<Vec<u8>> {
        self.inner.lock().unwrap().sent_features.clone()
    }

    pub fn sent_output_reports(&self) -> Vec<Vec<u8>> {
        self.inner.lock().unwrap().sent_outputs.clone()
    }

    pub fn clear_logs(&self) {
        let mut g = self.inner.lock().unwrap();
        g.sent_features.clear();
        g.sent_outputs.clear();
    }
}

impl HidTransport for SimulatedHidTransport {
    fn info(&self) -> &DiscoveredHidDevice {
        &self.info
    }

    fn is_simulated(&self) -> bool {
        true
    }

    fn close(&self) {}

    fn send_feature_report(&self, report: &[u8]) -> Result<()> {
        let cb = {
            let mut g = self.inner.lock().unwrap();
            g.sent_features.push(report.to_vec());
            g.on_send.clone()
        };
        if let Some(f) = cb {
            f(report);
        }
        Ok(())
    }

    fn get_feature_report(&self, report_id: u8, length: usize) -> Result<Vec<u8>> {
        let cb = self.inner.lock().unwrap().on_get.clone();
        if let Some(f) = cb {
            return Ok(f(report_id, length));
        }
        let mut buf = vec![0u8; length];
        if !buf.is_empty() {
            buf[0] = report_id;
        }
        Ok(buf)
    }

    fn write_output_report(&self, report: &[u8]) -> Result<()> {
        self.inner.lock().unwrap().sent_outputs.push(report.to_vec());
        Ok(())
    }

    fn read_input_report(&self, _timeout_ms: i32) -> Result<Vec<u8>> {
        let mut g = self.inner.lock().unwrap();
        if g.queued_inputs.is_empty() {
            Ok(Vec::new())
        } else {
            Ok(g.queued_inputs.remove(0))
        }
    }

    fn poll_input_activity(&self) -> Result<bool> {
        let mut g = self.inner.lock().unwrap();
        if g.queued_inputs.is_empty() {
            return Ok(false);
        }
        let saw = g
            .queued_inputs
            .iter()
            .any(|pkt| has_nonzero_input_payload(pkt));
        g.queued_inputs.clear();
        Ok(saw)
    }
}

pub struct LinuxHidrawTransport {
    info: DiscoveredHidDevice,
    fd: Mutex<Option<RawFd>>,
}

impl LinuxHidrawTransport {
    pub fn open(dev: DiscoveredHidDevice) -> Result<Self> {
        let cpath = CString::new(dev.path.as_str())
            .map_err(|_| PerryError::Transport(format!("Invalid device path: {}", dev.path)))?;
        // SAFETY: `cpath` is a valid NUL-terminated string living across the syscall.
        let fd = unsafe { libc::open(cpath.as_ptr(), libc::O_RDWR | libc::O_CLOEXEC | libc::O_NONBLOCK) };
        if fd < 0 {
            let err = std::io::Error::last_os_error();
            if err.raw_os_error() == Some(libc::EACCES) || err.raw_os_error() == Some(libc::EPERM) {
                return Err(PerryError::Transport(format!(
                    "Permission denied opening {} — click 'Sync udev Rules' in Modules or run `perry-modctl sync-udev --apply`",
                    dev.path
                )));
            }
            return Err(PerryError::Transport(format!(
                "Cannot open {}: {err}",
                dev.path
            )));
        }
        // SAFETY: `fd` is a valid open file descriptor just returned by `libc::open`.
        let flock_rc = unsafe { libc::flock(fd, libc::LOCK_EX | libc::LOCK_NB) };
        if flock_rc < 0 {
            let err = std::io::Error::last_os_error();
            // SAFETY: `fd` is owned here and not yet moved into `Self`.
            unsafe { libc::close(fd) };
            if err.raw_os_error() == Some(libc::EWOULDBLOCK)
                || err.raw_os_error() == Some(libc::EAGAIN)
            {
                return Err(PerryError::Transport(format!(
                    "HID device is in use by another process: {}",
                    dev.path
                )));
            }
            return Err(PerryError::Transport(format!(
                "Cannot lock {}: {err}",
                dev.path
            )));
        }
        Ok(Self {
            info: dev,
            fd: Mutex::new(Some(fd)),
        })
    }
    fn lock_fd(&self) -> std::sync::MutexGuard<'_, Option<RawFd>> {
        self.fd.lock().unwrap_or_else(|e| e.into_inner())
    }
}

impl Drop for LinuxHidrawTransport {
    fn drop(&mut self) {
        self.close();
    }
}

impl HidTransport for LinuxHidrawTransport {
    fn info(&self) -> &DiscoveredHidDevice {
        &self.info
    }

    fn is_simulated(&self) -> bool {
        false
    }

    fn close(&self) {
        if let Some(fd) = self.lock_fd().take() {
            // SAFETY: `fd` is exclusively owned by `self.fd` and taken once before closing.
            unsafe {
                libc::flock(fd, libc::LOCK_UN);
                libc::close(fd);
            }
        }
    }

    fn send_feature_report(&self, report: &[u8]) -> Result<()> {
        let req = hidiocsfeature_checked(report.len())?;
        let guard = self.lock_fd();
        let fd = guard
            .ok_or_else(|| PerryError::Transport("HID transport closed".into()))?;
        let mut buf = report.to_vec();
        // SAFETY: `fd` is valid and open while `guard` is held; `buf` holds `buf.len()` writable
        // bytes matching the ioctl's checked 14-bit size field.
        let rc = unsafe { libc::ioctl(fd, req, buf.as_mut_ptr()) };
        if rc < 0 {
            return Err(PerryError::Transport(format!(
                "HIDIOCSFEATURE failed: {}",
                std::io::Error::last_os_error()
            )));
        }
        Ok(())
    }

    fn get_feature_report(&self, report_id: u8, length: usize) -> Result<Vec<u8>> {
        let req = hidiocgfeature_checked(length)?;
        let guard = self.lock_fd();
        let fd = guard
            .ok_or_else(|| PerryError::Transport("HID transport closed".into()))?;
        let mut buf = vec![0u8; length];
        buf[0] = report_id;
        // SAFETY: `fd` is valid and open while `guard` is held; `buf` holds `length` initialized
        // bytes matching the ioctl's checked 14-bit size field.
        let rc = unsafe { libc::ioctl(fd, req, buf.as_mut_ptr()) };
        if rc < 0 {
            return Err(PerryError::Transport(format!(
                "HIDIOCGFEATURE failed: {}",
                std::io::Error::last_os_error()
            )));
        }
        buf.truncate((rc as usize).min(length));
        Ok(buf)
    }

    fn write_output_report(&self, report: &[u8]) -> Result<()> {
        if report.is_empty() {
            return Err(PerryError::Transport("Empty HID output report".into()));
        }
        let guard = self.lock_fd();
        let fd = guard
            .ok_or_else(|| PerryError::Transport("HID transport closed".into()))?;
        let mut off = 0usize;
        let deadline = Instant::now() + Duration::from_millis(500);
        while off < report.len() {
            // SAFETY: `fd` is open under `guard`; slice pointer and length remain inside `report`.
            let n = unsafe {
                libc::write(
                    fd,
                    report[off..].as_ptr().cast::<c_void>(),
                    report.len() - off,
                )
            };
            if n > 0 {
                off += n as usize;
                continue;
            }
            let err = std::io::Error::last_os_error();
            match err.raw_os_error() {
                Some(libc::EINTR) => continue,
                Some(libc::EAGAIN) => {
                    if Instant::now() >= deadline {
                        return Err(PerryError::Transport("HID output write timed out".into()));
                    }
                    let mut pfd = libc::pollfd {
                        fd,
                        events: libc::POLLOUT,
                        revents: 0,
                    };
                    // SAFETY: `pfd` points to a valid initialized stack struct of length 1.
                    unsafe { libc::poll(&mut pfd, 1, 50) };
                }
                _ => {
                    return Err(PerryError::Transport(format!(
                        "HID output write failed: {err}"
                    )));
                }
            }
        }
        Ok(())
    }

    fn read_input_report(&self, timeout_ms: i32) -> Result<Vec<u8>> {
        let guard = self.lock_fd();
        let Some(fd) = *guard else {
            return Ok(Vec::new());
        };
        let deadline = Instant::now() + Duration::from_millis(timeout_ms.max(0) as u64);
        loop {
            let rem_ms = if timeout_ms > 0 {
                let now = Instant::now();
                if now >= deadline {
                    return Ok(Vec::new());
                }
                (deadline - now).as_millis().min(i32::MAX as u128) as i32
            } else {
                0
            };
            let mut pfd = libc::pollfd {
                fd,
                events: libc::POLLIN,
                revents: 0,
            };
            // SAFETY: `pfd` is a valid initialized stack struct of length 1.
            let rc = unsafe { libc::poll(&mut pfd, 1, rem_ms) };
            if rc < 0 {
                if std::io::Error::last_os_error().raw_os_error() == Some(libc::EINTR) {
                    continue;
                }
                return Ok(Vec::new());
            }
            if rc == 0 || (pfd.revents & libc::POLLIN) == 0 {
                return Ok(Vec::new());
            }
            let mut buf = vec![0u8; 1024];
            // SAFETY: `fd` is valid under `guard`; `buf` is exclusively owned with `buf.len()` writable bytes.
            let n = unsafe { libc::read(fd, buf.as_mut_ptr().cast::<c_void>(), buf.len()) };
            if n < 0 {
                if std::io::Error::last_os_error().raw_os_error() == Some(libc::EINTR) {
                    continue;
                }
                return Ok(Vec::new());
            }
            if n == 0 {
                return Ok(Vec::new());
            }
            buf.truncate((n as usize).min(buf.len()));
            return Ok(buf);
        }
    }

    fn poll_input_activity(&self) -> Result<bool> {
        let guard = self.lock_fd();
        let Some(fd) = *guard else {
            return Ok(false);
        };
        let mut pfd = libc::pollfd {
            fd,
            events: libc::POLLIN,
            revents: 0,
        };
        // SAFETY: `pfd` is a valid initialized stack struct of length 1.
        let rc = unsafe { libc::poll(&mut pfd, 1, 0) };
        if rc <= 0 || (pfd.revents & libc::POLLIN) == 0 {
            return Ok(false);
        }
        let mut dump = [0u8; 256];
        let mut saw = false;
        loop {
            // SAFETY: `fd` is valid under `guard`; `dump` is an initialized stack buffer of 256 bytes.
            let n = unsafe { libc::read(fd, dump.as_mut_ptr().cast::<c_void>(), dump.len()) };
            if n < 0 {
                if std::io::Error::last_os_error().raw_os_error() == Some(libc::EINTR) {
                    continue;
                }
                break;
            }
            if n == 0 {
                break;
            }
            if has_nonzero_input_payload(&dump[..n as usize]) {
                saw = true;
            }
        }
        Ok(saw)
    }
}

pub fn open_hid_transport(dev: DiscoveredHidDevice) -> Result<Box<dyn HidTransport>> {
    if dev.simulated {
        Ok(Box::new(SimulatedHidTransport::new(dev)))
    } else {
        Ok(Box::new(LinuxHidrawTransport::open(dev)?))
    }
}

fn read_trimmed(p: &Path) -> Option<String> {
    std::fs::read_to_string(p).ok().map(|s| s.trim().to_string())
}

fn find_usb_device_parent(dev_link: &Path) -> Option<PathBuf> {
    let mut cur = dev_link.canonicalize().ok()?;
    loop {
        if cur.join("idVendor").exists() && cur.join("idProduct").exists() {
            return Some(cur);
        }
        if !cur.pop() {
            return None;
        }
    }
}

pub fn discover_hid_devices(match_filter: &[UsbMatchRule]) -> Vec<DiscoveredHidDevice> {
    let mut out = Vec::new();
    let sys_hidraw = Path::new("/sys/class/hidraw");
    let Ok(rd) = std::fs::read_dir(sys_hidraw) else {
        return out;
    };
    let mut entries: Vec<PathBuf> = rd
        .flatten()
        .map(|e| e.path())
        .filter(|p| {
            p.file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.starts_with("hidraw"))
        })
        .collect();
    entries.sort();

    for entry in entries {
        let dev_link = entry.join("device");
        let Some(parent) = find_usb_device_parent(&dev_link) else {
            continue;
        };
        let (Some(vid_s), Some(pid_s)) = (
            read_trimmed(&parent.join("idVendor")),
            read_trimmed(&parent.join("idProduct")),
        ) else {
            continue;
        };
        let (Ok(vid), Ok(pid)) = (
            u16::from_str_radix(&vid_s, 16),
            u16::from_str_radix(&pid_s, 16),
        ) else {
            continue;
        };

        if !match_filter.is_empty()
            && !match_filter
                .iter()
                .any(|r| (r.bus == "hid" || r.bus == "usb") && r.vid == vid && r.pid == pid)
        {
            continue;
        }

        let name = entry
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("hidraw");
        let mut dev = DiscoveredHidDevice {
            path: format!("/dev/{name}"),
            vid,
            pid,
            manufacturer: read_trimmed(&parent.join("manufacturer")).unwrap_or_default(),
            product: read_trimmed(&parent.join("product"))
                .unwrap_or_else(|| "USB HID Peripheral".into()),
            serial: read_trimmed(&parent.join("serial")).unwrap_or_default(),
            interface_num: -1,
            ..Default::default()
        };

        if let Ok(resolved_dev) = dev_link.canonicalize() {
            if let Some(iface_s) = resolved_dev
                .parent()
                .and_then(|p| read_trimmed(&p.join("bInterfaceNumber")))
            {
                if let Ok(n) = i32::from_str_radix(&iface_s, 16) {
                    dev.interface_num = n;
                }
            }
            if let Ok(desc) = std::fs::read(resolved_dev.join("report_descriptor")) {
                if !desc.is_empty() {
                    let (up, u, ups, us) = parse_descriptor_usage(&desc);
                    dev.usage_page = up;
                    dev.usage = u;
                    dev.usage_pages = ups;
                    dev.usages = us;
                }
            }
        }

        if !match_filter.is_empty() && !dev.matches_any(match_filter) {
            continue;
        }
        out.push(dev);
    }

    out
}

// ---------------------------------------------------------------------------
// Event-driven libudev hotplug monitor (zero idle polling)
// ---------------------------------------------------------------------------

#[link(name = "udev")]
unsafe extern "C" {
    fn udev_new() -> *mut c_void;
    fn udev_unref(udev: *mut c_void) -> *mut c_void;
    fn udev_monitor_new_from_netlink(udev: *mut c_void, name: *const c_char) -> *mut c_void;
    fn udev_monitor_unref(mon: *mut c_void) -> *mut c_void;
    fn udev_monitor_filter_add_match_subsystem_devtype(
        mon: *mut c_void,
        subsystem: *const c_char,
        devtype: *const c_char,
    ) -> c_int;
    fn udev_monitor_enable_receiving(mon: *mut c_void) -> c_int;
    fn udev_monitor_get_fd(mon: *mut c_void) -> c_int;
    fn udev_monitor_receive_device(mon: *mut c_void) -> *mut c_void;
    fn udev_device_get_action(dev: *mut c_void) -> *const c_char;
    fn udev_device_unref(dev: *mut c_void) -> *mut c_void;
}

pub struct UdevHotplugMonitor {
    udev: *mut c_void,
    mon: *mut c_void,
    fd: RawFd,
}

// SAFETY: `udev` and `mon` are uniquely owned by `UdevHotplugMonitor` and only mutated via
// `&mut self` (`drain_changes`) or dropped once; moving ownership to another thread is sound.
unsafe impl Send for UdevHotplugMonitor {}

impl Default for UdevHotplugMonitor {
    fn default() -> Self {
        Self::new()
    }
}

impl UdevHotplugMonitor {
    pub fn new() -> Self {
        let mut s = Self {
            udev: std::ptr::null_mut(),
            mon: std::ptr::null_mut(),
            fd: -1,
        };
        // SAFETY: `udev` and `mon` pointers returned by libudev are checked non-null before use
        // and stored directly in `s` so `Drop` releases each handle at most once.
        unsafe {
            let udev = udev_new();
            if udev.is_null() {
                return s;
            }
            s.udev = udev;
            let mon = udev_monitor_new_from_netlink(udev, c"udev".as_ptr());
            if mon.is_null() {
                return s;
            }
            s.mon = mon;
            udev_monitor_filter_add_match_subsystem_devtype(mon, c"hidraw".as_ptr(), std::ptr::null());
            udev_monitor_filter_add_match_subsystem_devtype(mon, c"usb".as_ptr(), c"usb_device".as_ptr());
            if udev_monitor_enable_receiving(mon) < 0 {
                return s;
            }
            let raw_fd = udev_monitor_get_fd(mon);
            if raw_fd >= 0 {
                let flags = libc::fcntl(raw_fd, libc::F_GETFL, 0);
                if flags >= 0 {
                    libc::fcntl(raw_fd, libc::F_SETFL, flags | libc::O_NONBLOCK);
                }
                let fdf = libc::fcntl(raw_fd, libc::F_GETFD, 0);
                if fdf >= 0 {
                    libc::fcntl(raw_fd, libc::F_SETFD, fdf | libc::FD_CLOEXEC);
                }
                s.fd = raw_fd;
            }
        }
        s
    }

    pub fn raw_fd(&self) -> Option<RawFd> {
        (self.fd >= 0).then_some(self.fd)
    }

    pub fn drain_changes(&mut self) -> bool {
        if self.mon.is_null() || self.fd < 0 {
            return false;
        }
        let mut changed = false;
        // SAFETY: `self.mon` is non-null and uniquely borrowed via `&mut self`; each returned `dev`
        // pointer is checked non-null and unreffed before the loop continues.
        unsafe {
            loop {
                let dev = udev_monitor_receive_device(self.mon);
                if dev.is_null() {
                    break;
                }
                let act_ptr = udev_device_get_action(dev);
                if !act_ptr.is_null() {
                    if let Ok(act) = CStr::from_ptr(act_ptr).to_str() {
                        if matches!(act, "add" | "remove" | "change" | "bind" | "unbind") {
                            changed = true;
                        }
                    }
                }
                udev_device_unref(dev);
            }
        }
        changed
    }
}

impl Drop for UdevHotplugMonitor {
    fn drop(&mut self) {
        // SAFETY: `self.mon` and `self.udev` are non-null only when acquired in `new()` and are
        // released once on drop (`mon` before its parent `udev`).
        unsafe {
            if !self.mon.is_null() {
                udev_monitor_unref(self.mon);
            }
            if !self.udev.is_null() {
                udev_unref(self.udev);
            }
        }
    }
}
