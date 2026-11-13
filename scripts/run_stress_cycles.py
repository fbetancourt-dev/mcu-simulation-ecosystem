#!/usr/bin/env python3
import subprocess
import time
import sys

def main():
    runs = 3
    results = []
    print("=" * 70, flush=True)
    print("🚀 EXECUTING 3 CONSECUTIVE MASTER HARDENING REGRESSION RUNS", flush=True)
    print("=" * 70, flush=True)

    for i in range(1, runs + 1):
        print(f"\n>>> [STRESS ITERATION {i}/{runs}] Starting...", flush=True)
        t0 = time.time()

        # Step 1: verify_all_ecosystem_peripherals.py
        p1 = subprocess.run([sys.executable, "verify_all_ecosystem_peripherals.py"], text=True)
        if p1.returncode != 0:
            print(f"❌ Run {i} FAILED at verify_all_ecosystem_peripherals.py with code {p1.returncode}", flush=True)
            sys.exit(1)

        # Step 2: verify_svd_parity.py
        p2 = subprocess.run([sys.executable, "scripts/verify_svd_parity.py"], text=True)
        if p2.returncode != 0:
            print(f"❌ Run {i} FAILED at verify_svd_parity.py with code {p2.returncode}", flush=True)
            sys.exit(1)

        dt = time.time() - t0
        results.append((i, dt))
        print(f"✅ [STRESS ITERATION {i}/{runs}] COMPLETED 100% PASS in {dt:.2f}s", flush=True)

    print("\n" + "=" * 70, flush=True)
    print("🎉 ALL 3 CONSECUTIVE MASTER HARDENING RUNS COMPLETED WITH 100% PASS!", flush=True)
    for r_i, r_dt in results:
        print(f"  • Cycle {r_i}: 100% PASS ({r_dt:.2f}s)", flush=True)
    print("=" * 70 + "\n", flush=True)

if __name__ == "__main__":
    main()
