# EvoFox Phantom Air protocol notes

This document separates what the app can prove from what it merely knows the UI should expose. That distinction matters because the Instant A825's `0x18` command can write controller memory. Replaying a memory image from a different A825 mouse is not a configuration operation—it can overwrite firmware.

## Identity and interfaces

- USB VID:PID: `30fa:1440`
- USB strings: manufacturer `INSTANT`, product `USB  Gaming Mouse`
- Interface 0: normal mouse input, report ID `0x01`
- Interface 1: keyboard/media reports and the vendor configuration feature report
- Configuration report: ID `0x07`, seven data bytes, eight bytes total

The app discovers the matching `hidraw` node through sysfs, verifies the VID/PID, then confirms that its HID descriptor declares report ID `0x07`. It never chooses a device solely because its node happens to be `/dev/hidraw1`.

## Confirmed live lighting reports

All integers below are hexadecimal.

### Color register

```text
07 14 XR GB 00 00 00 00
```

- `X` is the even slot number: `0, 2, 4, 6, 8, A`.
- `R`, `G`, and `B` are inverted four-bit channels (`F - channel / 16`).
- Six packets update the six DPI/lighting color registers.

### Animation

```text
07 13 FF MS DN -B M- 00
```

- `M` is split across the high nibble of byte 3 and byte 6.
- `S` is speed `0..5`.
- `D` is direction `0..1`.
- `N` is the LED mask; the known device-wide value is `B`.
- Brightness is encoded inversely in byte 5.

The standard A825 values observed in the open implementation are direct/static `0A`, multicolor breathing `01`, fill/drain `03`, loop `04`, spectrum `06`, rainbow `07`, breathing `08`, alternate breathing `09`, flicker `B8`, star-trek `B9`, ripple `BA`, and enraptured `BB`. “Off” is direct mode after all six colors are set to black.

## Confirmed memory protocol

The exact EvoFox application writes controller memory with report ID `07`, command `18`:

```text
07 18 OP OFFSET ADDRESS_LO ADDRESS_HI VALUE LAST_OFFSET
```

- `03` stages one byte.
- `09` commits the staged block.
- `00` exits the transaction.
- `05` requests one byte; the returned feature report contains it at byte 1.
- Controller pages are 32 bytes. The implementation refuses a write that crosses a page.

Captured persistent fields are `0008` (six button registers), `0015..0017` (six DPI scale nibbles), `0018` (active stage), `0019` (enabled mask), `001A` (double-click timing), `001E` (polling divisor), and `0020..0031` (eighteen 8-bit inverted `(G, R, B)` per-stage DPI indicator bytes, followed by `ff 3f` at `0032..0033`). The divisors are `7,3,1,0` for 125, 250, 500, and 1000 Hz. DPI code 9 is skipped by the sensor scale.

Live rapid-fire timing uses `07 17 HI LO 00 00 00 00`. The app reads every owned byte before writing, stores an atomic backup, reads it back after writing, and rolls back already changed fragments if any operation fails.

## Persistent versus live state

The controller keeps **persistent memory** and a **live runtime** that can disagree. Persistent writes read back correctly while the running firmware continues using stale values — demonstrated when an identity button table read back perfectly yet the physical right button still produced a left click. The runtime only reloads the persistent table when USB power is removed:

- `usbreset` and software re-enumeration do **not** clear the stale mapping.
- Physically unplugging the mouse for roughly ten seconds does.
- DPI-state writes, in contrast, have taken effect immediately in practice; the button table is the proven problem case.

Consequences for this implementation:

1. Apply is a sparse diff against freshly read blocks. Identical blocks are never re-committed just to "nudge" the runtime — that behavior previously reactivated unwanted DPI on unrelated edits.
2. Readback verification proves bytes were stored, not that behavior changed. The UI therefore reports "written and read back", never "verified working".
3. Button repair is explicit: force-rewrite of block `0x08` followed by guided physical replug. The official 89-transaction baseline replay ([BASELINE.md](BASELINE.md)) remains the full recovery path for severe divergence.

## Baseline capture

The vendor utility's complete reset sequence for this exact mouse is preserved under `fixtures/vendor-capture/` (SHA-256 `61b59c88…f9c5e`, parsed by `scripts/vendor_capture.py`). Its interpreted state — identity buttons, all six DPI stages enabled, Stage 2 · 1200 DPI active, 1000 Hz polling — is documented in [BASELINE.md](BASELINE.md).

## Safety boundary

The app writes only the independently differenced fields above and the confirmed live commands. It does not expose arbitrary addresses, send firmware blobs, or replay another mouse's memory image. Keyboard shortcuts, media actions, pointer scaling, and user macros deliberately use evdev/uinput instead of guessed controller bytecode.
