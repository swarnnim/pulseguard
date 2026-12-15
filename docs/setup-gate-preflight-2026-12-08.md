# QNX setup gate — preflight done 8 Dec 2026 (evening)

The feasibility plan put the setup gate on 9 Dec with "Cloud9 23:30"
as the only listed conflict. That understates 9 Dec: Syntax Squad
sprint 10:15–14:30 IST (operative close), CodeEncoders submit target
12:00 / deadline 18:00, Syntax finale 17:00–20:00, Looker BI 22:30,
Cloud9 build session 23:30, WhosThat360 close 23:59. A half-day
first-time SDP setup cannot start cold that day.

So the gate was pre-run tonight as far as it can go without Sam's
myQNX account:

## Host verified (this machine, 8 Dec ~17:20 IST)

- **Ubuntu 24.04.5 LTS, x86_64** — QSTI-for-QEMU supported host. ✔
- **Disk: 56 GB free** — SDP (~6.4 GB) + images fit with room. ✔
- **QEMU 8.2.2 installed tonight** (`qemu-system-x86`, `qemu-utils`);
  `qemu-img` present. ✔
- **No /dev/kvm** → QEMU runs under **TCG emulation only**. QNX boots
  under TCG, but slower, and timing is distorted (see flaw fix below).
  Guest RAM budget: host has 7.8 GB total — run the guest at 512 MB–1 GB.
- **4 cores** — SDP build of PulseGuard is seconds; fine.

## PulseGuard skeleton built + host pipeline tested tonight

- `target/pulseguard.c` — watchdog: ChannelCreate + SIGEV_PULSE timer
  scan (50 ms), MsgReceive heartbeats, deadline kill/respawn with
  CLOCK_MONOTONIC detection/restart timing, HTTP /status JSON.
- `target/worker.c` — MsgSend heartbeat worker, absolute-time pacing.
- `host/pulseguard_cli.py` + `host/sim_target.py` — **tested live**:
  kill control-loop → detected 298 ms → restarted 216 ms → Markdown
  health report generated. The target serves the identical JSON shape,
  so 11 Dec build day starts from a proven pipeline.

## Flaw found & fixed (strict-judge pass)

**TCG jitter is not QNX scheduler jitter.** Under emulation, wake-up
jitter numbers measure the emulator, not QNX priority scheduling —
a QNX judge would spot this instantly. Fix applied in code, README,
and report template: detection/restart bounds are the headline
evidence; jitter is reported as a labelled relative indicator, with
the KVM/hardware path named. PulseGuard's demo (kill → bounded
restart, live) is unaffected by TCG.

## Revised gate slot

**Wed 9 Dec 20:00–22:00 IST** — after the Syntax finale ends (20:00),
before Looker BI (22:30). With QEMU pre-installed and the skeleton
ready, the gate shrinks to: licence in account → SDP install →
`mkqnximage` boot → hello-world + PulseGuard build on target.
Budget ~90 min. Fail = skip QNX cleanly, nothing else on the
calendar moves. Build days 11 + 14 Dec and submit 15 Dec 22:00 IST
stand as planned.

## The two Sam-only steps remaining

1. **myQNX account + QNX Everywhere licence form** — account creation
   and licence acceptance in Sam's name (samrock9589@gmail.com).
   QNX says the licence can take up to 1 hour to appear, so this is
   worth doing tonight or tomorrow morning, ahead of the 20:00 gate.
2. **Public YouTube demo (<3 min)** — rules require it; needs Sam's
   explicit yes (BHAGWA WARRIOR demo channel).

Both are one tap in the accompanying message. On yes: licence step
runs first, gate check-in fires 9 Dec 20:00 IST, and PulseGuard's
repo goes public once the target build verifies.
