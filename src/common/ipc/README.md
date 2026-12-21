# common/ipc

Shared `/dev/ipc/chN` channel readers and protocol framers (`IPC` group in
`src/common/common.mk`, also included in `BASE`). Never open a `/dev/ipc/chN`
device directly: `dev-ipc` gives every reader a copy of a channel, and any
open reader that stops reading stalls that channel for every other reader in
the system (including `MMI3GApplication` and `ndr`; see
[docs/vehicle-data.md](../../../docs/vehicle-data.md) §2.2).

## Files

- `ipc.h` / `ipc.c` — raw C fan-out reader (`ipc_subscribe`, `ipc_unsubscribe`,
  `ipc_stop`, `ipc_state`): one reader thread per channel, started on first
  subscriber, kept draining until process exit.
- `ch8.h` — `/dev/ipc/ch8` panel button / rotary knob message layout (pure).
- `ipc4.h` / `ipc4.cpp` — `/dev/ipc/ch4` telegram framing (`FA DE`), MOST
  header parser, BAP stream parser, hex helper (pure, host-tested).
- `ch4.h` / `ch4.cpp` — shared ch4 framed hub (`ipc4::subscribe`,
  `ipc4::unsubscribe`, `ipc4::stats`): one `ipc4::Splitter` and the >20%
  counter-gap safety guard (`ipc_stop(4)` if `dev-ipc` ever shares instead of
  copying).
- `ipc5.h` / `ipc5.cpp` — `/dev/ipc/ch5` record framing and tag names (pure,
  host-tested).
- `ch5.h` / `ch5.cpp` — shared ch5 framed hub (`ipc5::subscribe`,
  `ipc5::unsubscribe`, `ipc5::stats`): one `ipc5::Splitter`.

## Usage

- Raw channel reads (e.g. ch8 buttons): `ipc_subscribe(8, cb, arg, "name")`.
- Framed ch4 MOST/BAP telegrams: `ipc4::subscribe(handler, "name", on_stop)`.
- Framed ch5 vehicle records: `ipc5::subscribe(handler, "name")`.
- Both `ipc4::subscribe` and `ipc5::subscribe` open their channel on demand
  via `ipc_subscribe` and can be used independently by `common/camera`,
  `common/vehicle`, and apps without coupling them together.
