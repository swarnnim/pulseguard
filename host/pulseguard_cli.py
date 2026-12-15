#!/usr/bin/env python3
"""PulseGuard host CLI.

Polls the target's /status endpoint (QNX target or simulator — same
JSON shape), renders a live health view, and can export a one-page
Markdown health report for the submission/codelab.

Usage:
  python3 pulseguard_cli.py --url http://127.0.0.1:8765/status
  python3 pulseguard_cli.py --url http://127.0.0.1:8765/status --kill control-loop
  python3 pulseguard_cli.py --url http://127.0.0.1:8765/status --report report.md
"""
import argparse
import json
import sys
import urllib.request


def fetch(url):
    with urllib.request.urlopen(url, timeout=5) as resp:
        return json.loads(resp.read().decode())


def render(status):
    lines = []
    lines.append(f"PulseGuard — {status['target']}")
    lines.append(f"Uptime: {status['uptime_s']}s")
    lines.append("")
    lines.append(f"{'worker':<16}{'state':<18}{'beats':>7}{'age ms':>8}{'jit mean':>10}{'jit max':>9}{'restarts':>10}")
    for w in status["workers"]:
        lines.append(
            f"{w['name']:<16}{w['state']:<18}{w['heartbeats']:>7}"
            f"{w['last_beat_age_ms']:>8}{w['jitter_mean_ms']:>10}"
            f"{w['jitter_max_ms']:>9}{w['restarts']:>10}"
        )
    if status["restart_log"]:
        lines.append("")
        lines.append("Restart log (watchdog evidence):")
        for r in status["restart_log"]:
            lines.append(
                f"  t+{r['at_s']}s  {r['worker']}: missed heartbeat detected "
                f"after {r['detected_after_ms']} ms, restarted in {r['restarted_in_ms']} ms"
            )
    return "\n".join(lines)


def report(status):
    rows = "\n".join(
        f"| {w['name']} | {w['state']} | {w['heartbeats']} | "
        f"{w['jitter_mean_ms']} | {w['jitter_max_ms']} | {w['restarts']} |"
        for w in status["workers"]
    )
    restarts = "\n".join(
        f"- t+{r['at_s']}s — **{r['worker']}**: detected after "
        f"{r['detected_after_ms']} ms, restarted in {r['restarted_in_ms']} ms"
        for r in status["restart_log"]
    ) or "- No restarts recorded."
    return f"""# PulseGuard health report

Target: {status['target']} · Uptime: {status['uptime_s']}s

| Worker | State | Heartbeats | Jitter mean (ms) | Jitter max (ms) | Restarts |
|---|---|---|---|---|---|
{rows}

## Watchdog restart evidence

{restarts}

> Timing note: detection and restart latencies above are measured
> (monotonic clock), not asserted. Jitter collected on the host or
> under QEMU TCG emulation is a relative indicator only;
> scheduler-grade jitter needs KVM or hardware. PulseGuard labels
> the source in every report.
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--url", default="http://127.0.0.1:8765/status")
    ap.add_argument("--kill", metavar="WORKER", help="trigger a demo crash")
    ap.add_argument("--report", metavar="PATH", help="write Markdown health report")
    args = ap.parse_args()

    if args.kill:
        base = args.url.rsplit("/status", 1)[0]
        print(fetch(f"{base}/kill/{args.kill}"))

    try:
        status = fetch(args.url)
    except Exception as exc:
        print(f"Cannot reach target at {args.url}: {exc}", file=sys.stderr)
        return 1

    print(render(status))
    if args.report:
        with open(args.report, "w") as fh:
            fh.write(report(status))
        print(f"\nReport written to {args.report}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
