# PulseGuard health report

Target: host watchdog (measured; QNX 8.0 target serves identical JSON) · Uptime: 3.7s

| Worker | State | Heartbeats | Jitter mean (ms) | Jitter max (ms) | Restarts |
|---|---|---|---|---|---|
| sensor-reader | running | 37 | 0.034 | 0.197 | 0 |
| control-loop | running | 35 | 0.053 | 0.216 | 1 |
| telemetry | running | 19 | 0.03 | 0.092 | 0 |

## Watchdog restart evidence

- t+2.3s — **control-loop**: detected after 306 ms, restarted in 0.4 ms

> Timing note: detection and restart latencies above are measured
> (monotonic clock), not asserted. Jitter collected on the host or
> under QEMU TCG emulation is a relative indicator only;
> scheduler-grade jitter needs KVM or hardware. PulseGuard labels
> the source in every report.
