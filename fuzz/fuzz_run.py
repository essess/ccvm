#!/usr/bin/env python3
import argparse
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

def main():
    ap = argparse.ArgumentParser(description="Run ccvm libFuzzer harness until Ctrl-C (tees output to log).")
    ap.add_argument("target", choices=["load", "builder", "all"], default="all", nargs="?")
    ap.add_argument("--max-len", type=int, default=4096)
    ap.add_argument("--jobs", type=int, default=1, help="libFuzzer -jobs/-workers value")
    args = ap.parse_args()

    root = Path(__file__).resolve().parent.parent
    os.chdir(root)

    subprocess.check_call(["make", "fuzz-build"])

    ts = time.strftime("%Y%m%d-%H%M%S")
    logdir = root / "build" / "fuzz-logs"
    logdir.mkdir(parents=True, exist_ok=True)
    log = logdir / f"fuzz-{args.target}-{ts}.log"

    targets = []
    if args.target in ("load", "all"):
        targets.append(("./build/fuzz_load", "build/corpus_load"))
    if args.target in ("builder", "all"):
        targets.append(("./build/fuzz_builder", "build/corpus_builder"))

    for _, corpus in targets:
        Path(corpus).mkdir(parents=True, exist_ok=True)

    print(f"Logging to {log}")
    print("Press Ctrl-C to stop.")

    procs = []
    with open(log, "ab", buffering=0) as lf:
        def tee(line):
            sys.stdout.buffer.write(line)
            sys.stdout.buffer.flush()
            lf.write(line)
            lf.flush()

        def stop(*_):
            tee(b"\nStopping fuzzers...\n")
            for p in procs:
                try: p.send_signal(signal.SIGINT)
                except Exception: pass

        signal.signal(signal.SIGINT, stop)
        signal.signal(signal.SIGTERM, stop)

        for binpath, corpus in targets:
            cmd = [binpath, corpus, f"-max_len={args.max_len}"]
            if args.jobs > 1:
                cmd += [f"-jobs={args.jobs}", f"-workers={args.jobs}"]
            tee(("$ " + " ".join(cmd) + "\n").encode())
            p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=1)
            procs.append(p)

        # stream output (if multiple, interleaved by polling)
        if len(procs) == 1:
            p = procs[0]
            assert p.stdout
            for line in p.stdout:
                tee(line)
            p.wait()
        else:
            # simple round-robin read
            streams = [p.stdout for p in procs if p.stdout]
            while any(p.poll() is None for p in procs):
                did = False
                for s in streams:
                    try:
                        line = s.readline()
                    except Exception:
                        line = b""
                    if line:
                        tee(line); did=True
                if not did:
                    time.sleep(0.1)
            for s in streams:
                for line in s:
                    tee(line)

    return 0

if __name__ == "__main__":
    raise SystemExit(main())
