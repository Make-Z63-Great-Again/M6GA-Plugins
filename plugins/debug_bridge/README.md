# debug_bridge — Plan A on-card FDBG business plugin

This portable EL0 `.wlm` is the business half of the Plan A debug bridge split.
The camera Port keeps only the fixed PTP hook/trampoline, APP_READY/preimage
gates, recovery/revocation and typed privilege primitives on
`camera.debug.control` (ABI 1). This plugin owns:

- FDBG v2 wire validation and FDBR response framing.
- Request-id replay cache (same id + same bytes replays the prior response;
  same id + different bytes returns `INTEGRITY`).
- The asynchronous `PTP_NEXT -> typed primitive -> PTP_COMMIT` state machine,
  including invalid-frame and cancelled/stale job handling.
- Menu labels/actions and the enable state machine exposed through the stock
  UI service, plus the volatile `CONFIG_GET/SET` semantics (RAM debug slots,
  never reported as persistent `GATE.CFG`).

The module has no raw memory addresses or pointer-bearing wire records, never
opens a Flash/NOR/NAND/NVM path, and has no host-triggerable enable path. Card
writes still require the Port's separate menu-gated write permission and
SHA-256 verification with atomic replacement under `A:\FENESTRA\`.

## What a connected computer can do

While USB debug is enabled, the computer on the USB cable can read camera
memory, registers and logs, press camera keys and touch the menus, change
plugin switches, and read, write and delete files under `A:\FENESTRA\` (within
the limits above). There is no password: any program on that computer can do
it. Enable it only for debugging, with a computer you trust, and disable it
afterwards.

## Menu

| id | control | label |
|---|---|---|
| `1` | page | Debug bridge |
| `2` | dialog | USB debug status |
| `3` | action | Enable USB debug |
| `4` | action | Disable USB debug |
| `5` | dialog | Debug trigger state |

On C2.01 the stock UI may reject module controls; the PTP control plane still
works when the Port's local menu arm has enabled the feature.

## Build

From `plugins/debug_bridge/` in this repository, with `FENESTRA_SDK` pointing at the matching
M6GA-Fenestra source tree (contains `camera.debug.control` v1):

```sh
python3 -B "$FENESTRA_SDK/fenestra.py" module src/module.c \
  --id debug_bridge --version 0.2.0 --portable \
  --required 0x310000 --optional 0x0 \
  --feature-id org.m6ga.debug_bridge \
  --requires service:camera.debug.control \
  --emit-manifest --output-dir build/debug_bridge
```

`--required 0x310000` = QUERY | MENU | BINDING. Output is `debug_bridge.wlm`
and `debug_bridge.manifest.json`.

## Supported range and verification

Nikon Z6III firmware C2.01 with the Plan A M6GA-Fenestra Port exposing
`camera.debug.control` version 1. The matching shared SDK manifest is recorded
in the implementation report. This branch was validated by host-side unit
fixtures and a clean `.wlm` build only; no QEMU cold boot, real-camera test,
or physical card write was run for this change. New feature default: off.
