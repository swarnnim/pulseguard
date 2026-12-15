# PulseGuard Codelab — a QNX-native watchdog in an afternoon

PulseGuard supervises worker processes the QNX way: workers heartbeat
over synchronous message passing, a timer pulse drives deadline
scanning, and a missed heartbeat triggers a measured respawn. This
codelab takes you from zero to a killed-and-restarted worker with a
one-page evidence report.

**You will build:** a watchdog service (`target/pulseguard.c`), a
supervised worker (`target/worker.c`), and a host CLI
(`host/pulseguard_cli.py`) that renders live health and exports the
report. A host watchdog (`host/sim_target.py`) lets you run the full
pipeline before any QNX target exists.

## 1. Run the host pipeline first (2 minutes, no QNX needed)

```sh
python3 host/sim_target.py &
python3 host/pulseguard_cli.py --kill control-loop
python3 host/pulseguard_cli.py --report report.md
```

Expected: three workers beating, then `control-loop` shows 1 restart
with detection and restart latencies in the log. Verified
15 Dec 2026 (measured): kill → detected after 306 ms → respawned
in 0.4 ms.

The host watchdog runs the same deadline-scan logic as the target
and speaks the exact JSON shape the QNX target serves at `/status`,
so everything you test here transfers unchanged. Its latencies are
measured with a monotonic clock, never asserted.

## 2. Understand the QNX design (the part that matters)

Three QNX primitives do all the work — no polling threads:

- **Channels and connections.** PulseGuard creates a channel with
  `ChannelCreate`; each worker `ConnectAttach`es to it. The channel
  is the rendezvous point for every heartbeat.
- **Synchronous message passing.** Workers `MsgSend` a heartbeat and
  block until PulseGuard `MsgReply`s. A hung worker therefore blocks
  visibly at a known point instead of silently queueing messages —
  the failure mode is observable by construction.
- **Timer pulses.** A `SIGEV_PULSE` timer delivers a pulse to the
  watchdog at a fixed period; each pulse triggers one deadline scan
  at watchdog priority, independent of worker load. Detection latency
  is bounded by the scan period plus the missed-beat threshold, and
  PulseGuard measures the real number with `CLOCK_MONOTONIC` on every
  incident instead of asserting the bound.

## 3. Build for QNX 8.0 (QEMU x86_64)

Prerequisites: QNX SDP 8.0 (free non-commercial licence via QNX
Everywhere), a QEMU target image built with `mkqnximage`, and the SDP
environment sourced on the host.

```sh
qcc -Vgcc_ntox86_64 -o pulseguard target/pulseguard.c -lsocket
qcc -Vgcc_ntox86_64 -o worker target/worker.c
```

Deploy both binaries to the target (SSH), then on the target:

```sh
./pulseguard
```

## 4. Watch it catch a failure

From the host, point the CLI at the target — same commands as the
simulator, different URL:

```sh
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status --kill control-loop
python3 host/pulseguard_cli.py --url http://<target-ip>:8765/status --report report.md
```

The report is the deliverable: per-worker heartbeats, jitter, restart
count, and the incident log with measured detection/restart
latencies.

## 5. Read the timing honestly

Detection and restart bounds are the primary evidence. Jitter figures
collected under QEMU TCG emulation (no KVM) are relative indicators,
not scheduler-grade measurements — PulseGuard labels them as such in
every report. On KVM or real hardware the identical code path yields
true scheduler jitter; nothing in the design changes.

## Where the QNX connection lives

- `target/pulseguard.c` — `ChannelCreate`, `MsgReceive`/`MsgReply`,
  `SIGEV_PULSE` scan timer, respawn with measured latencies.
- `target/worker.c` — heartbeat loop over `MsgSend`.
- `host/` — developer tooling for QNX 8.0 targets: live view, fault
  injection, evidence report.

Licence: MIT. QNX SDP content is not redistributed; this repo holds
only original source and build instructions.
