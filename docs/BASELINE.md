# Official Phantom Air baseline capture

Source: USB capture of the EvoFox Phantom Air 3.0 utility resetting this exact
mouse (VID:PID `30fa:1440`). This replay, followed by a physical power cycle,
is the only sequence proven to restore correct button behavior after the
controller runtime diverges from persistent memory.

## Fixture integrity

| File | Purpose |
|---|---|
| `evofox-capture-baseline.bin` | Raw hidmon-style feature-report stream |
| `anko.pcapng` | Related USB pcap of the same session |
| `SHA256SUMS` | Integrity manifest |

The disassembly excerpts of the vendor utility (`apply-functions.asm`,
`427a90.asm`) were used during analysis but are **not distributed** with this
repository for copyright reasons; their hashes remain in `SHA256SUMS` for the
author's local copies.

The baseline binary SHA-256 must always equal:

```
61b59c883357d3c02cc0c60ec476c4b9e80ce879574d61e154ce4269315f9c5e
```

Parse it with `python3 scripts/vendor_capture.py` (defaults to the fixture).

## Capture summary

- 89 staged command-`0x18` memory transactions.
- 91 direct frames, almost all of which are transaction terminators
  (`07 18 00 <addr> …`). The final direct frame `07 18 10 …` precedes the last
  exit frame and has no known meaning; it is part of the replayed stream.

## Interpreted persistent state written by the vendor utility

| Address | Bytes | Meaning |
|---|---|---|
| `0001` | `03` | Unknown single flag byte |
| `0008` | `21 22 23 24 25 26 00 00` | Identity button table (left, middle, right, back, forward, DPI) |
| `0010` | `00 00 00 30 08 36 cf 28` | DPI scale nibbles at `15..17`: `0,8,3,6,c,f`; unknown `30` at `13` |
| `0018` | `19 3f 32 00 f2 ff 00 00` | Active stage `19` (= Stage 2 · 1200 DPI), enable mask `3f` (all six), double-click `32`, polling `00` (1000 Hz); unknown `f2 ff` at `1c..1d` |
| `0020..02c8` | zeros except below | Page sweep to a clean state |
| `0044..0049` | `21 22 23 24 25 26` | Identity table copy inside page 1 |
| `0050`, `0060` | `21 22 23 24 25 26 …` | Further identity table copies |
| `006e` | `00 04` | Small tail write |
| `0070` | `08 04 10 04 18 04 40 71` | Small tail write |
| `0078` | `00 20 04` | Small tail write |
| `007f` | `00` | Single-byte tail write |

## Consequences for this project

1. The vendor "factory" state enables **all six** DPI stages with **Stage 2
   (1200 DPI)** active — not a single 12,800-DPI stage.
2. Recovery requires replaying the complete transaction list verbatim and then
   removing USB power for roughly ten seconds. `usbreset` does not clear the
   stale live mapping.
3. Writes to persistent memory do not become live behavior until that power
   cycle, at least for the button table. Any GUI repair operation must pair a
   forced button-block recommit with guided replug instructions.
