# Feature and safety matrix

| Area | Editor | Linux storage | Live hardware | Onboard persistence |
|---|---:|---:|---:|---:|
| Device discovery and connection | — | — | Yes | — |
| Four profiles | Yes | Yes | Selected profile applies | Active map |
| Six button assignments | Yes | Yes | Native HID or Linux service | Native actions |
| Six DPI stages, enable bits, colors | Yes | Yes | Yes | Values and mask |
| 125/250/500/1000 Hz polling | Yes | Yes | Yes, verified | Yes |
| RGB effects, color, speed, brightness, direction | Yes | Yes | Yes | Device behavior determines retention |
| Lighting off | Yes | Yes | Yes | Device behavior determines retention |
| Scroll, double-click, fire timing | Yes | Yes | Yes | Timing where supported |
| Up to 12 macros and event sequences | Yes | Yes | evdev/uinput | Host service |
| Raw firmware/memory flashing | No | No | Intentionally refused | Intentionally refused |

Native actions include mouse buttons, DPI loop/down, profile/mode loop, lighting loop, double click, rapid fire, and disabled. Arbitrary shortcuts, media, precision hold, scroll multiplication, and macros are implemented through Linux's evdev/uinput layer. The DPI button is controller-only, so host-side actions are offered on buttons 1–5. Raw firmware/memory flashing remains intentionally unavailable.
