"""Parse hidmon-style HID capture streams of the EvoFox Phantom Air utility.

The capture format is a flat sequence of length-prefixed frames:
four little-endian bytes of requested length, four little-endian bytes of
captured length, then the captured payload. Frames whose payload is a
command-0x18 feature report are grouped into staged memory transactions;
every other report is returned as a direct live report.
"""

from __future__ import annotations

import sys
from dataclasses import dataclass
from pathlib import Path

BASELINE_CAPTURE = Path(__file__).resolve().parent.parent / "fixtures/vendor-capture/evofox-capture-baseline.bin"
EXPECTED_BASELINE_SHA256 = "61b59c883357d3c02cc0c60ec476c4b9e80ce879574d61e154ce4269315f9c5e"


@dataclass(frozen=True, slots=True)
class MemoryTransaction:
    address: int
    data: bytes


def parse_capture(raw: bytes) -> tuple[list[MemoryTransaction], list[bytes]]:
    """Return grouped memory transactions and direct (non-memory) reports."""
    packets: list[bytes] = []
    position = 0
    while position < len(raw):
        if position + 8 > len(raw):
            raise ValueError(f"Truncated frame header at byte {position}")
        requested = int.from_bytes(raw[position:position + 4], "little")
        captured = int.from_bytes(raw[position + 4:position + 8], "little")
        packet = raw[position + 8:position + 8 + captured]
        if requested not in (0, captured):
            raise ValueError(f"Frame at byte {position} requested {requested}, captured {captured}")
        if len(packet) != captured:
            raise ValueError(f"Truncated frame body at byte {position}")
        packets.append(packet)
        position += 8 + captured

    transactions: list[MemoryTransaction] = []
    pending: dict[int, dict[int, int]] = {}
    direct: list[bytes] = []
    for packet in packets:
        if len(packet) != 8 or packet[:2] != b"\x07\x18":
            direct.append(packet)
            continue
        operation, offset = packet[2], packet[3]
        address = int.from_bytes(packet[4:6], "little")
        value, last = packet[6], packet[7]
        if operation == 0x03:
            staged = pending.setdefault(address, {})
            if offset in staged:
                raise ValueError(f"Offset {offset} staged twice for address 0x{address:04x}")
            staged[offset] = value
        elif operation == 0x09 and address in pending:
            staged = pending.pop(address)
            missing = set(range(last + 1)) - set(staged)
            if missing:
                raise ValueError(f"Address 0x{address:04x} committed with unstaged offsets {sorted(missing)}")
            transactions.append(MemoryTransaction(address, bytes(staged[index] for index in range(last + 1))))
        else:
            direct.append(packet)
    return transactions, direct


def load_baseline() -> tuple[list[MemoryTransaction], list[bytes]]:
    """Load the official 89-transaction baseline captured from this mouse."""
    return parse_capture(BASELINE_CAPTURE.read_bytes())


def format_summary(transactions: list[MemoryTransaction], direct: list[bytes]) -> str:
    lines = [f"transactions={len(transactions)} direct={len(direct)}"]
    for transaction in transactions:
        lines.append(
            f"{transaction.address:04x} {len(transaction.data):3d} "
            f"{transaction.data.hex(' ')}"
        )
    lines.extend("direct " + packet.hex(" ") for packet in direct)
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    arguments = argv if argv is not None else sys.argv[1:]
    path = Path(arguments[0]) if arguments else BASELINE_CAPTURE
    transactions, direct = parse_capture(path.read_bytes())
    print(format_summary(transactions, direct))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
