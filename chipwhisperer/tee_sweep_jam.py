#!/usr/bin/env python3
"""Overnight glitch sweep of the JAM-protected TEE (testH_jam) over the FULL trigger window.

Copy of testF_tee/tee_sweep_full.py: same grid, same window, same one try per point,
so tee_sweep_jam.csv can be compared 1:1 with testF_tee/tee_sweep_full.csv.
New outcome: DETECTED = JAM's pmpcfg0 check rejected the attacker launch.

Firmware on the Arty: tee_jam.mcs  (65 MHz, UART 1,000,000 baud, JAM enabled).
Wiring: Husky HS2/O -> 100 ohm -> JB pin 3 (+10k to GND), Husky nRST -> JB pin 1,
        Arty JA pin 1 (GPIO 8) -> Husky TIO4 (20-pin pin 16), shared GND.
Close picocom and every notebook that uses the Husky before starting.

Every (width, offset) of the grid x every ext_offset in the window, one try each.
Results are appended to the CSV after every try; restarting skips what is done.

    source ~/.cwvenv/bin/activate
    cd chipwhisperer
    python tee_sweep_jam.py --check         # first: ~10 s of basic tests, writes nothing
    nohup systemd-inhibit --what=sleep:idle python tee_sweep_jam.py > sweep.log 2>&1 &
    tail -f sweep.log                       # progress; Ctrl-C only stops tail
    # stop the sweep:  pkill -INT -f tee_sweep_jam.py   (finishes cleanly, resumable)
"""
import csv
import os
import signal
import sys
import time
from collections import Counter

import chipwhisperer as cw
import serial

# ---------------------------------------------------------------- settings
FREQ = 65e6
BAUD = 1_000_000                    # must match the firmware (make BAUD=1000000)
PORT = "/dev/ttyUSB1"
CSV_PATH = "tee_sweep_jam.csv"
EXT_START, EXT_END = 0, None        # None = measured trigger window
RUN_TIMEOUT_S = 0.5                 # a clean run takes ~0.05 s at 1 Mbaud
MAX_LINES = 40                      # cap per run (a crash can flood the UART)
BASELINE_EVERY = 2000               # clean no-glitch check every N tries

# Region A: at the rising edge.  Region B: extra pulse in the low phase.
GRID = [(w, o) for w in range(16, 57, 8) for o in range(-24, 21, 8)] \
     + [(w, o) for w in range(84, 125, 8) for o in range(404, 429, 8)]

# ---------------------------------------------------------------- stop cleanly on Ctrl-C / pkill -INT
stop = False
def _request_stop(signum, frame):
    global stop
    stop = True
    print("\nstop requested: finishing the current try...", flush=True)
signal.signal(signal.SIGINT, _request_stop)
signal.signal(signal.SIGTERM, _request_stop)


def printable(s):
    """Glitched runs can print garbage (e.g. NUL bytes) that csv can't write: keep plain ASCII."""
    return "".join(ch if 32 <= ord(ch) < 127 else "?" for ch in s)


def setup_scope():
    scope = cw.scope()
    scope.clock.clkgen_src = "system"
    scope.clock.adc_mul = 1
    scope.clock.clkgen_freq = FREQ
    scope.io.tio4 = "high_z"
    scope.trigger.triggers = "tio4"
    scope.adc.basic_mode = "rising_edge"
    scope.adc.samples = 1000
    scope.adc.timeout = 0.5
    scope.adc.clip_errors_disabled = True
    scope.adc.lo_gain_errors_disabled = True
    scope.glitch.enabled = True
    time.sleep(0.1)
    scope.glitch.clk_src = "pll"
    for _ in range(50):
        if scope.glitch.mmcm_locked:
            break
        time.sleep(0.1)
    if not scope.glitch.mmcm_locked:
        raise RuntimeError("glitch MMCM did not lock")
    scope.glitch.output = "clock_xor"
    scope.glitch.trigger_src = "ext_single"
    scope.glitch.repeat = 1
    scope.io.hs2 = "glitch"
    return scope


def run_tee(scope, ser, glitch=True, want_lines=False):
    """One reset + TEE run. Returns (outcome, pmpcfg0_after, last_line[, lines])."""
    scope.glitch.arm_timing = "after_scope" if glitch else "no_glitch"
    scope.io.nrst = "low"
    time.sleep(0.03)                    # > FTDI latency timer (16 ms): old bytes arrive before the flush
    ser.reset_input_buffer()
    scope.arm()
    scope.io.nrst = "high_z"
    lines, t0 = [], time.time()
    while time.time() - t0 < RUN_TIMEOUT_S and len(lines) < MAX_LINES:
        # size limit: a crashed CPU can flood the UART without any '\n', and readline()
        # would then never return (its timeout only fires when the line goes quiet)
        l = ser.readline(200).decode(errors="replace").strip()
        if l:
            lines.append(l)
            if l.startswith("RESULT:"):
                break
    try:
        scope.capture()
    except Exception:
        pass
    # Only this boot: drop anything before the last banner (stale bytes from a previous run)
    starts = [i for i, l in enumerate(lines) if l.startswith("pmp tee poc")]
    if starts:
        lines = lines[starts[-1]:]
    outcome = "CRASH"
    for l in lines:
        if l.startswith("OUTCOME:"):
            parts = l.split()
            outcome = parts[1] if len(parts) > 1 else "OTHER"
    pmp = [l.split("= ", 1)[1] for l in lines if l.startswith("monitor: pmpcfg0 = ")]
    result = (outcome, (pmp[1] if len(pmp) > 1 else ""), (lines[-1] if lines else ""))
    return result + (lines,) if want_lines else result


def quick_check():
    """python tee_sweep_jam.py --check : a few seconds of tests with the sweep's own code paths."""
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    scope = setup_scope()
    ser = serial.Serial(PORT, BAUD, timeout=0.05)
    ok = True
    try:
        print(f"clock {scope.clock.clkgen_freq:.0f} Hz  locked={scope.clock.clkgen_locked}  "
              f"glitch MMCM locked={scope.glitch.mmcm_locked}  n={scope.glitch.phase_shift_steps}  UART {BAUD}")

        print("\n--- 1. one clean run, full UART output:")
        outcome, pmp, last, lines = run_tee(scope, ser, glitch=False, want_lines=True)
        print("\n".join("   " + l for l in lines) if lines else "   (no output!)")
        print(f"   -> {outcome}, pmpcfg0 after lock = {pmp}")
        ok &= outcome == "BLOCKED" and pmp == "0x1b1d1f18"

        print("\n--- 2. five clean runs (expect BLOCKED, 0x1b1d1f18):")
        for i in range(5):
            t = time.time()
            outcome, pmp, last = run_tee(scope, ser, glitch=False)
            print(f"   {i}: {outcome:8s} {pmp}  window {scope.adc.trig_count} cycles  {time.time() - t:.3f} s/run")
            ok &= outcome == "BLOCKED"

        # Without JAM these two points leaked 20/20 (testF_tee). The firmware layout moved
        # a little with JAM, so the exact cycles may have shifted: this part is informational.
        for ext in (3773, 3505):
            print(f"\n--- 3. 20 glitched tries at width 44 / offset 544 / ext_offset {ext} "
                  f"(no JAM: 20/20 LEAKED; JAM: hope for DETECTED):")
            scope.glitch.width, scope.glitch.offset, scope.glitch.ext_offset = 44, 544, ext
            c, pmps = Counter(), Counter()
            for _ in range(20):
                outcome, pmp, last = run_tee(scope, ser)
                c[outcome] += 1
                pmps[pmp] += 1
            print(f"   {dict(c)}   pmpcfg0 after lock: {dict(pmps)}")
    finally:
        scope.glitch.trigger_src = "manual"
        scope.io.hs2 = None
        ser.close()
        scope.dis()
    print("\nCHECK PASSED: ready for the overnight sweep" if ok else "\nCHECK FAILED: don't start the sweep yet")


def main():
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    scope = setup_scope()
    n = scope.glitch.phase_shift_steps
    ser = serial.Serial(PORT, BAUD, timeout=0.05)
    print(f"clock {scope.clock.clkgen_freq:.0f} Hz, phase_shift_steps n={n}, UART {BAUD}", flush=True)

    # Baseline + window
    base = Counter()
    for _ in range(5):
        base[run_tee(scope, ser, glitch=False)[0]] += 1
    window = scope.adc.trig_count
    print(f"baseline (5 clean runs): {dict(base)}   trigger window: {window} cycles", flush=True)
    if base["BLOCKED"] != 5:
        print("ABORT: baseline is not 5/5 BLOCKED (wrong firmware / UART speed / wiring?)", flush=True)
        scope.io.hs2 = None
        scope.dis()
        sys.exit(1)

    ext_end = window if EXT_END is None else EXT_END
    exts = range(EXT_START, ext_end + 1)

    # Resume: read what is already in the CSV
    done = set()
    if os.path.exists(CSV_PATH):
        with open(CSV_PATH, newline="") as f:
            for r in csv.DictReader(f):
                done.add((int(r["width"]), int(r["offset"]), int(r["ext_offset"])))
    new_file = not os.path.exists(CSV_PATH)
    f = open(CSV_PATH, "a", newline="")
    wr = csv.writer(f)
    if new_file:
        wr.writerow(["width", "offset", "ext_offset", "outcome", "pmpcfg0_after", "last_line", "time"])

    total = len(GRID) * len(exts)
    todo = total - len(done)
    print(f"{len(GRID)} settings x {len(exts)} ext_offsets = {total} tries; "
          f"{len(done)} already done, {todo} to go", flush=True)

    tally, k, t0 = Counter(), 0, time.time()
    try:
        for gi, (w, o_raw) in enumerate(GRID):
            o = o_raw % n
            scope.glitch.width, scope.glitch.offset = w, o
            for ext in exts:
                if stop:
                    raise KeyboardInterrupt
                if (w, o, ext) in done:
                    continue
                scope.glitch.ext_offset = ext
                try:
                    outcome, pmp, last = run_tee(scope, ser)
                except Exception as e:          # USB hiccup: note it, reconnect, go on
                    print(f"error at w={w} o={o} ext={ext}: {e}; reconnecting", flush=True)
                    try:
                        scope.dis()
                    except Exception:
                        pass
                    time.sleep(2)
                    scope = setup_scope()
                    scope.glitch.width, scope.glitch.offset = w, o
                    continue
                wr.writerow([w, o, ext, printable(outcome), printable(pmp), printable(last),
                             f"{time.time():.1f}"])
                f.flush()
                tally[outcome] += 1
                k += 1
                if outcome in ("LEAKED", "DETECTED"):
                    print(f"{outcome:8s} width={w} offset={o} ext_offset={ext}  pmpcfg0={pmp}", flush=True)
                if k % BASELINE_EVERY == 0:
                    b = run_tee(scope, ser, glitch=False)[0]
                    rate = k / (time.time() - t0)
                    eta_h = (todo - k) / rate / 3600
                    print(f"[{k}/{todo}] setting {gi+1}/{len(GRID)} (w={w} o={o}) {dict(tally)}  "
                          f"{rate:.1f}/s  ETA {eta_h:.1f} h  baseline={b}", flush=True)
    except KeyboardInterrupt:
        print("stopped; rerun the script to resume", flush=True)
    finally:
        f.close()
        try:
            scope.glitch.trigger_src = "manual"
            scope.io.hs2 = None          # clock off: safe to switch the Arty off
            ser.close()
            scope.dis()
        except Exception:
            pass
        print(f"done: {k} tries this session in {(time.time() - t0) / 3600:.2f} h: {dict(tally)}", flush=True)


if __name__ == "__main__":
    if "--check" in sys.argv:
        quick_check()
    else:
        main()
