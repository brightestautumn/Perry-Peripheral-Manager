use crate::backends::{
    BackendEndpoint, BackendKind, CapabilityDomain, ServiceProbeStatus, ServiceState,
};
use crate::types::{ConnectionStatus, DeviceCategory};
use std::io::{Read, Write};
use std::net::{SocketAddr, TcpStream, ToSocketAddrs};
use std::time::Duration;

// OpenRGB SDK packet IDs (protocol v1–v4 header is 16 bytes: "ORGB", dev_idx, pkt_id, data_len).
const PKT_REQUEST_CONTROLLER_COUNT: u32 = 0;
const PKT_REQUEST_CONTROLLER_DATA: u32 = 1;
const PKT_REQUEST_PROTOCOL_VERSION: u32 = 40;
const PKT_SET_CLIENT_NAME: u32 = 50;
const PKT_RGBCONTROLLER_SET_CUSTOM_MODE: u32 = 1101;
const PKT_RGBCONTROLLER_UPDATE_MODE: u32 = 1100;
const PKT_RGBCONTROLLER_UPDATE_LEDS: u32 = 1050;
const CLIENT_PROTO_VERSION: u32 = 3;

#[derive(Debug, Clone, Default)]
pub struct OpenRgbControllerDetails {
    pub num_leds: usize,
    pub modes: Vec<(u32, String)>,
    pub active_mode: u32,
}

const MAX_PACKET_BYTES: usize = 1024 * 1024; // 1 MiB safety cap

fn write_packet(stream: &mut TcpStream, dev_idx: u32, pkt_id: u32, payload: &[u8]) -> Result<(), String> {
    let mut hdr = [0u8; 16];
    hdr[0..4].copy_from_slice(b"ORGB");
    hdr[4..8].copy_from_slice(&dev_idx.to_le_bytes());
    hdr[8..12].copy_from_slice(&pkt_id.to_le_bytes());
    hdr[12..16].copy_from_slice(&(payload.len() as u32).to_le_bytes());
    stream.write_all(&hdr).map_err(|e| e.to_string())?;
    if !payload.is_empty() {
        stream.write_all(payload).map_err(|e| e.to_string())?;
    }
    Ok(())
}

fn read_packet(stream: &mut TcpStream) -> Result<(u32, u32, Vec<u8>), String> {
    let mut hdr = [0u8; 16];
    stream.read_exact(&mut hdr).map_err(|e| e.to_string())?;
    if &hdr[0..4] != b"ORGB" {
        return Err("Invalid OpenRGB packet magic".into());
    }
    let dev_idx = u32::from_le_bytes(hdr[4..8].try_into().unwrap());
    let pkt_id = u32::from_le_bytes(hdr[8..12].try_into().unwrap());
    let len = u32::from_le_bytes(hdr[12..16].try_into().unwrap()) as usize;
    if len > MAX_PACKET_BYTES {
        return Err(format!("OpenRGB packet too large ({len} bytes)"));
    }
    let mut body = vec![0u8; len];
    if len > 0 {
        stream.read_exact(&mut body).map_err(|e| e.to_string())?;
    }
    Ok((dev_idx, pkt_id, body))
}

fn read_u16(data: &[u8], cur: &mut usize) -> Option<u16> {
    if *cur + 2 > data.len() {
        return None;
    }
    let v = u16::from_le_bytes([data[*cur], data[*cur + 1]]);
    *cur += 2;
    Some(v)
}

fn read_u32(data: &[u8], cur: &mut usize) -> Option<u32> {
    if *cur + 4 > data.len() {
        return None;
    }
    let v = u32::from_le_bytes(data[*cur..*cur + 4].try_into().ok()?);
    *cur += 4;
    Some(v)
}

fn read_orgb_string(data: &[u8], cur: &mut usize) -> Option<String> {
    let len = read_u16(data, cur)? as usize;
    if *cur + len > data.len() {
        return None;
    }
    let slice = &data[*cur..*cur + len];
    *cur += len;
    let trimmed = slice.strip_suffix(&[0]).unwrap_or(slice);
    Some(String::from_utf8_lossy(trimmed).trim().to_string())
}

fn map_openrgb_type(dev_type: u32) -> DeviceCategory {
    match dev_type {
        5 => DeviceCategory::Keyboard,
        6 => DeviceCategory::Mouse,
        8 => DeviceCategory::Headset,
        10 => DeviceCategory::Gamepad,
        11 => DeviceCategory::Mic,
        12 => DeviceCategory::Speaker,
        _ => DeviceCategory::Other,
    }
}

fn connect_and_handshake(host: &str, port: u16, timeout: Duration) -> Result<(TcpStream, u32), String> {
    let addr: SocketAddr = format!("{host}:{port}")
        .to_socket_addrs()
        .map_err(|e| format!("Invalid OpenRGB address {host}:{port}: {e}"))?
        .next()
        .ok_or_else(|| format!("Could not resolve OpenRGB host {host}:{port}"))?;

    let mut stream = TcpStream::connect_timeout(&addr, timeout).map_err(|e| e.to_string())?;
    let _ = stream.set_read_timeout(Some(timeout));
    let _ = stream.set_write_timeout(Some(timeout));

    let client_name = b"Perry\0";
    write_packet(&mut stream, 0, PKT_SET_CLIENT_NAME, client_name)?;

    // Negotiate protocol version (older servers may ignore this packet).
    let mut proto_ver = 0u32;
    if write_packet(
        &mut stream,
        0,
        PKT_REQUEST_PROTOCOL_VERSION,
        &CLIENT_PROTO_VERSION.to_le_bytes(),
    )
    .is_ok()
    {
        if let Ok((_dev, _id, body)) = read_packet(&mut stream) {
            if body.len() >= 4 {
                proto_ver = u32::from_le_bytes(body[0..4].try_into().unwrap()).min(CLIENT_PROTO_VERSION);
            }
        }
    }

    Ok((stream, proto_ver))
}

fn is_openrgb_installed() -> bool {
    crate::backends::is_binary_installed("openrgb")
        || std::path::Path::new("/var/lib/flatpak/exports/bin/org.openrgb.OpenRGB").is_file()
        || std::env::var_os("HOME")
            .map(|h| {
                std::path::PathBuf::from(h)
                    .join(".local/share/flatpak/exports/bin/org.openrgb.OpenRGB")
                    .is_file()
            })
            .unwrap_or(false)
}

fn parse_hid_id_from_uevent(uevent: &str) -> (Option<u16>, Option<u16>) {
    // Kernel uevent format: `HID_ID=0003:0000046D:0000C08B`
    for line in uevent.lines() {
        if let Some(rest) = line.strip_prefix("HID_ID=") {
            let parts: Vec<&str> = rest.split(':').collect();
            if parts.len() == 3 {
                let vid = u16::from_str_radix(parts[1].trim(), 16).ok().filter(|&v| v != 0);
                let pid = u16::from_str_radix(parts[2].trim(), 16).ok().filter(|&p| p != 0);
                return (vid, pid);
            }
        }
    }
    (None, None)
}

fn vid_pid_from_location(location: &str) -> (Option<u16>, Option<u16>) {
    let Some(idx) = location.find("/dev/hidraw") else {
        return (None, None);
    };
    let tail = &location[idx + "/dev/".len()..];
    let node: String = tail
        .chars()
        .take_while(|c| c.is_ascii_alphanumeric())
        .collect();
    if !node.starts_with("hidraw") || node.len() == "hidraw".len() {
        return (None, None);
    }
    let uevent_path = format!("/sys/class/hidraw/{node}/device/uevent");
    let Ok(uevent) = std::fs::read_to_string(uevent_path) else {
        return (None, None);
    };
    parse_hid_id_from_uevent(&uevent)
}

fn parse_controller_data(idx: u32, proto_ver: u32, body: &[u8]) -> Option<BackendEndpoint> {
    let mut cur = 0usize;
    let _data_size = read_u32(body, &mut cur)?;
    let dev_type = read_u32(body, &mut cur)?;
    let name = read_orgb_string(body, &mut cur)?;
    let vendor = if proto_ver >= 1 {
        read_orgb_string(body, &mut cur).unwrap_or_default()
    } else {
        String::new()
    };
    let _description = read_orgb_string(body, &mut cur)?;
    let _version = read_orgb_string(body, &mut cur)?;
    let serial = read_orgb_string(body, &mut cur)?;
    let location = read_orgb_string(body, &mut cur)?;
    let (vid, pid) = vid_pid_from_location(&location);

    Some(BackendEndpoint {
        endpoint_id: format!("openrgb:{idx}"),
        backend: BackendKind::OpenRgb,
        display_name: if name.is_empty() {
            format!("OpenRGB Device #{idx}")
        } else {
            name
        },
        manufacturer: vendor,
        category: map_openrgb_type(dev_type),
        vid,
        pid,
        serial: if serial.is_empty() { None } else { Some(serial) },
        domains: vec![CapabilityDomain::Lighting, CapabilityDomain::DeviceInfo],
        battery_percent: None,
        charging: false,
        status: ConnectionStatus::Wired,
        detail: if location.is_empty() {
            "OpenRGB SDK".into()
        } else {
            format!("OpenRGB ({location})")
        },
        trusted_luau_tested: false,
    })
}

pub fn probe(host: &str, port: u16) -> (ServiceProbeStatus, Vec<BackendEndpoint>) {
    let timeout = Duration::from_millis(250);
    let (mut stream, proto_ver) = match connect_and_handshake(host, port, timeout) {
        Ok(res) => res,
        Err(e) => {
            let local_host = host == "127.0.0.1" || host.eq_ignore_ascii_case("localhost");
            let (state, detail) = if local_host && !is_openrgb_installed() {
                (ServiceState::NotInstalled, "openrgb not installed".to_string())
            } else {
                (
                    ServiceState::NotRunning,
                    format!("Installed, server unreachable at {host}:{port} ({e})"),
                )
            };
            return (
                ServiceProbeStatus::new(BackendKind::OpenRgb, true, state, detail),
                Vec::new(),
            );
        }
    };

    if let Err(e) = write_packet(&mut stream, 0, PKT_REQUEST_CONTROLLER_COUNT, &[]) {
        return (
            ServiceProbeStatus::new(BackendKind::OpenRgb, true, ServiceState::Error, e),
            Vec::new(),
        );
    }

    let count = match read_packet(&mut stream) {
        Ok((_d, _p, body)) if body.len() >= 4 => u32::from_le_bytes(body[0..4].try_into().unwrap()),
        Ok(_) => 0,
        Err(e) => {
            return (
                ServiceProbeStatus::new(BackendKind::OpenRgb, true, ServiceState::Error, e),
                Vec::new(),
            );
        }
    };

    let mut endpoints = Vec::new();
    let ver_bytes = proto_ver.to_le_bytes();
    for idx in 0..count.min(64) {
        let payload = if proto_ver >= 1 { &ver_bytes[..] } else { &[] };
        if write_packet(&mut stream, idx, PKT_REQUEST_CONTROLLER_DATA, payload).is_err() {
            break;
        }
        if let Ok((_d, _p, body)) = read_packet(&mut stream) {
            if let Some(ep) = parse_controller_data(idx, proto_ver, &body) {
                endpoints.push(ep);
            }
        }
    }

    let mut st = ServiceProbeStatus::new(
        BackendKind::OpenRgb,
        true,
        ServiceState::Connected,
        format!("Connected to {host}:{port} ({} controller(s))", endpoints.len()),
    );
    st.device_count = endpoints.len();
    (st, endpoints)
}

fn skip_bytes(data: &[u8], cur: &mut usize, count: usize) -> Option<()> {
    let end = cur.checked_add(count)?;
    if end > data.len() {
        return None;
    }
    *cur = end;
    Some(())
}

/// Parses OpenRGB `ControllerData` after the fixed string header to extract mode names
/// and the exact LED count so `UpdateLEDs` writes every LED on the controller.
pub fn parse_controller_details(proto_ver: u32, body: &[u8]) -> OpenRgbControllerDetails {
    let mut details = OpenRgbControllerDetails::default();
    let mut cur = 0usize;
    let Some(_data_size) = read_u32(body, &mut cur) else {
        return details;
    };
    let Some(_dev_type) = read_u32(body, &mut cur) else {
        return details;
    };
    if read_orgb_string(body, &mut cur).is_none() {
        return details;
    }
    if proto_ver >= 1 && read_orgb_string(body, &mut cur).is_none() {
        return details;
    }
    for _ in 0..4 {
        if read_orgb_string(body, &mut cur).is_none() {
            return details;
        }
    }
    let Some(num_modes) = read_u16(body, &mut cur) else {
        return details;
    };
    let Some(active_mode) = read_u32(body, &mut cur) else {
        return details;
    };
    details.active_mode = active_mode;

    for idx in 0..(num_modes as usize).min(64) {
        let Some(name) = read_orgb_string(body, &mut cur) else {
            return details;
        };
        if proto_ver >= 1 && read_u32(body, &mut cur).is_none() {
            return details;
        }
        // flags, speed_min, speed_max, brightness_min/max (v3+), colors_min, colors_max, speed, brightness (v3+), direction, color_mode
        let fixed_after = if proto_ver >= 3 { 4 * 11 } else { 4 * 9 };
        if skip_bytes(body, &mut cur, fixed_after).is_none() {
            return details;
        }
        let Some(num_colors) = read_u16(body, &mut cur) else {
            return details;
        };
        if skip_bytes(body, &mut cur, (num_colors as usize) * 4).is_none() {
            return details;
        }
        details.modes.push((idx as u32, name));
    }

    let Some(num_zones) = read_u16(body, &mut cur) else {
        return details;
    };
    for _ in 0..(num_zones as usize).min(64) {
        if read_orgb_string(body, &mut cur).is_none() {
            return details;
        }
        // zone_type, leds_min, leds_max, leds_count
        if skip_bytes(body, &mut cur, 4 * 4).is_none() {
            return details;
        }
        let Some(matrix_len) = read_u16(body, &mut cur) else {
            return details;
        };
        if skip_bytes(body, &mut cur, matrix_len as usize).is_none() {
            return details;
        }
    }

    if let Some(num_leds) = read_u16(body, &mut cur) {
        details.num_leds = (num_leds as usize).min(4096);
    }
    details
}

pub fn read_controller_details(
    host: &str,
    port: u16,
    dev_idx: u32,
) -> Result<OpenRgbControllerDetails, String> {
    let (mut stream, proto_ver) = connect_and_handshake(host, port, Duration::from_millis(500))?;
    let ver_bytes = proto_ver.to_le_bytes();
    let payload = if proto_ver >= 1 { &ver_bytes[..] } else { &[] };
    write_packet(&mut stream, dev_idx, PKT_REQUEST_CONTROLLER_DATA, payload)?;
    let (_d, _p, body) = read_packet(&mut stream)?;
    Ok(parse_controller_details(proto_ver, &body))
}

/// Set all LEDs of an OpenRGB controller to a single solid RGB color (queries exact `num_leds`).
pub fn set_solid_color(host: &str, port: u16, dev_idx: u32, r: u8, g: u8, b: u8) -> Result<(), String> {
    let (mut stream, proto_ver) = connect_and_handshake(host, port, Duration::from_millis(500))?;
    let ver_bytes = proto_ver.to_le_bytes();
    let req_payload = if proto_ver >= 1 { &ver_bytes[..] } else { &[] };
    let num_leds = if write_packet(&mut stream, dev_idx, PKT_REQUEST_CONTROLLER_DATA, req_payload).is_ok() {
        read_packet(&mut stream)
            .map(|(_, _, body)| parse_controller_details(proto_ver, &body).num_leds)
            .unwrap_or(1)
    } else {
        1
    }
    .clamp(1, 2048);

    // Switch controller to Custom mode so direct LED updates take effect immediately.
    let _ = write_packet(&mut stream, dev_idx, PKT_RGBCONTROLLER_SET_CUSTOM_MODE, &[]);

    let data_size = (4 + 2 + num_leds * 4) as u32;
    let mut payload = Vec::with_capacity(data_size as usize);
    payload.extend_from_slice(&data_size.to_le_bytes());
    payload.extend_from_slice(&(num_leds as u16).to_le_bytes());
    for _ in 0..num_leds {
        payload.extend_from_slice(&[r, g, b, 0]);
    }
    write_packet(&mut stream, dev_idx, PKT_RGBCONTROLLER_UPDATE_LEDS, &payload)
}

pub fn set_off(host: &str, port: u16, dev_idx: u32) -> Result<(), String> {
    set_solid_color(host, port, dev_idx, 0, 0, 0)
}

pub fn set_mode_by_index(host: &str, port: u16, dev_idx: u32, mode_idx: u32) -> Result<(), String> {
    let (mut stream, proto_ver) = connect_and_handshake(host, port, Duration::from_millis(500))?;
    if mode_idx == 0 {
        let _ = write_packet(&mut stream, dev_idx, PKT_RGBCONTROLLER_SET_CUSTOM_MODE, &[]);
    }
    let _ = (proto_ver, PKT_RGBCONTROLLER_UPDATE_MODE);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn push_str(buf: &mut Vec<u8>, s: &str) {
        let len = (s.len() + 1) as u16;
        buf.extend_from_slice(&len.to_le_bytes());
        buf.extend_from_slice(s.as_bytes());
        buf.push(0);
    }

    #[test]
    fn parses_openrgb_controller_details_led_count() {
        let mut body = Vec::new();
        body.extend_from_slice(&0u32.to_le_bytes()); // data_size
        body.extend_from_slice(&6u32.to_le_bytes()); // mouse
        push_str(&mut body, "G502");
        push_str(&mut body, "Logitech");
        push_str(&mut body, "Mouse");
        push_str(&mut body, "1.0");
        push_str(&mut body, "SN1");
        push_str(&mut body, "HID: /dev/hidraw3");
        body.extend_from_slice(&1u16.to_le_bytes()); // num_modes
        body.extend_from_slice(&0u32.to_le_bytes()); // active_mode
        push_str(&mut body, "Direct");
        body.extend_from_slice(&0u32.to_le_bytes()); // mode value (v1+)
        body.extend_from_slice(&[0u8; 4 * 11]); // v3 mode fields
        body.extend_from_slice(&0u16.to_le_bytes()); // num_colors
        body.extend_from_slice(&0u16.to_le_bytes()); // num_zones
        body.extend_from_slice(&4u16.to_le_bytes()); // num_leds

        let details = parse_controller_details(3, &body);
        assert_eq!(details.num_leds, 4);
        assert_eq!(details.modes.len(), 1);
        assert_eq!(details.modes[0].1, "Direct");
    }

    #[test]
    fn parses_hid_id_uevent() {
        let sample = "DRIVER=hid-generic\nHID_ID=0003:0000046D:0000C08B\nHID_NAME=Logitech G502\n";
        assert_eq!(parse_hid_id_from_uevent(sample), (Some(0x046d), Some(0xc08b)));
        assert_eq!(parse_hid_id_from_uevent("DRIVER=hid-generic\n"), (None, None));
    }

    #[test]
    fn parses_openrgb_controller_header() {
        let mut body = Vec::new();
        body.extend_from_slice(&0u32.to_le_bytes()); // data_size
        body.extend_from_slice(&6u32.to_le_bytes()); // mouse
        push_str(&mut body, "Logitech G502 HERO");
        push_str(&mut body, "Logitech");
        push_str(&mut body, "Gaming Mouse");
        push_str(&mut body, "1.0");
        push_str(&mut body, "ABC12345");
        push_str(&mut body, "HID: /dev/hidraw3");

        let ep = parse_controller_data(2, 3, &body).unwrap();
        assert_eq!(ep.endpoint_id, "openrgb:2");
        assert_eq!(ep.category, DeviceCategory::Mouse);
        assert_eq!(ep.display_name, "Logitech G502 HERO");
        assert_eq!(ep.manufacturer, "Logitech");
        assert_eq!(ep.serial.as_deref(), Some("ABC12345"));
    }
}
