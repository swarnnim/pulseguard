# PulseGuard — QNX-native watchdog & heartbeat monitor

**QNX Global Hackathon entry · Category: Developer Tooling & Host Tools**
Also entered for: Best Use of QNX-specific Technologies · Best Codelab/Tutorial

PulseGuard supervises worker processes on QNX 8.0 the QNX way: workers
heartbeat over native message passing, a timer pulse drives deadline
scanning, missed heartbeats are detected within a bounded time, and
failed workers are respawned with measured detection/restart latencies.
A host CLI renders live health and exports a one-page evidence report.

## Why QNX-specific

- **Channels, connections, pulses** — `ChannelCreate` / `ConnectAttach` /
  `SIGEV_PULSE` timer pulses drive the watchdog scan; no polling threads.
- **Synchronous message passing** — workers `MsgSend` heartbeats;
  PulseGuard `MsgReceive`/`MsgReply`s, so a hung worker blocks visibly
  instead of silently queuing.
- **Priority scheduling** — the scan runs on the pulse at watchdog
  priority, independent of worker load.
- **Measured bounds** — detection latency and restart latency are timed
  with `CLOCK_MONOTONIC` and logged per incident.

## Layout

| Path | What |
|---|---|
| `target/pulseguard.c` | Watchdog service (QNX SDP 8.0, C) |
| `target/worker.c` | Supervised worker (heartbeats via MsgSend) |
| `host/pulseguard_cli.py` | Host CLI: live view, demo kill, Markdown report |
| `host/sim_target.py` | Host watchdog: same supervision logic + JSON as the target, latencies measured |
| `docs/codelab.md` | Step-by-step setup-to-demo tutorial (draft) |

## Build & run (QNX 8.0, QEMU x86_64)

Prereqs: QNX SDP 8.0 via QNX Everywhere (free non-commercial licence),
QEMU target image built with `mkqnximage`.

```sh
# On host, with SDP environment sourced:
qcc -Vgcc_ntox86_64 -o pulseguard target/pulseguard.c -lsocket
qcc -Vgcc_ntox86_64 -o worker target/worker.c

# Deploy to the QEMU target (SSH), then on target:
./pulseguard

# On host:
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status --kill control-loop
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status --report report.md
```

## Test without QNX (host pipeline)

```sh
python3 host/sim_target.py &
python3 host/pulseguard_cli.py --kill control-loop
python3 host/pulseguard_cli.py --report report.md
```

Verified 15 Dec 2026 (measured, monotonic clock): kill control-loop
→ missed heartbeat detected after 306 ms → worker respawned in
0.4 ms, report generated. The host watchdog runs the same
deadline-scan logic as the target; only the transport differs
(shared state on host, QNX message passing on target).

## Status (honest)

Host pipeline verified end-to-end 15 Dec 2026 (above). The QNX
target source (`target/`) is written against SDP 8.0 APIs
(ChannelCreate, MsgSend/MsgReceive/MsgReply, SIGEV_PULSE) and
syntax-checked; compiling and running it on a QNX 8.0 QEMU target
requires the SDP installer from a signed-in myQNX session. Until
that run is verified, no on-target numbers are claimed — every
number in this repo is labelled host-measured or target-measured.

## Timing honesty

Detection and restart bounds are the primary evidence. Jitter numbers
collected under QEMU **TCG emulation** (no KVM on the build host) are
relative indicators, not scheduler-grade measurements; PulseGuard
labels them as such in every report. On KVM or hardware the same code
path yields true scheduler jitter.

## Licence

MIT — see `LICENSE`. QNX SDP content is not redistributed; this repo
contains only original source and build instructions.
