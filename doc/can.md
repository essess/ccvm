# CAN / CAN FD integration notes

## Decided approach

- **Host pre-extracts (Option C).** The host parses the CAN/CAN FD frame and places only the
  fields actually used into designated slots. The VM does no CAN parsing.
- **Packed used fields into designated slots.** Rather than one slot per raw byte, the host
  extracts only the needed fields (id, rtr, dlc, std/ext, selected data bytes/signals) and
  writes them into their mapped slots. Memory scales with *used* signals, not frame size.
- **Host owns atomicity.** Host snapshots the received frame (copy from ISR/shared buffer)
  before parsing, so a concurrent update cannot tear the frame. Host writes all desired input
  slots before `ccvm_eval()` and reads outputs after it returns.
- **No reset between evals.** Internal state persists; only `ccvm_init()` wipes/resets state.
  Host loads all inputs with defaults at startup, then updates only the channels it needs.

## Why not VM-side parsing

- Keeps the VM pure C, generic, and small (no CAN-specific opcodes or pointer derefs).
- Avoids 64-byte (CAN FD) per-node slot bloat on embedded targets.
- Parsing logic lives in host code where the CAN stack already exists.

## Slot budget guidance

- A full CAN FD frame is up to 64 bytes. If you must store raw bytes in slots, pack into
  32-bit words (16 slots) and extract via bit ops, or prefer host extraction of only used fields.
- Slot count is uint16 (max 65535), but embedded RAM is the practical limit.

## I/O binding

- Frame fields are addressed by stable ids via `inputs[]`/`outputs[]` descriptors.
- Host resolves id -> index once at load/swap time (`ccvm_find_input`/`ccvm_find_output`),
  then drives I/O by integer index during eval.