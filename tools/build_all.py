"""Builds several PlatformIO environments at the same time and prints a short summary.

    python tools/build_all.py                 # all environments from platformio.ini
    python tools/build_all.py -e heltec_v4_sx1262 t3_v1_6_sx1276
    python tools/build_all.py --parallel 6 --jobs 3

Each environment runs as its own `pio run -e <env>` process with a log in
.pio/build-logs/<env>.log. Environments only share read-only packages, every one
has its own build and libdeps folder, so parallel builds do not interfere.
Exit code 0 when all environments built, 1 otherwise.

Speed: PlatformIO deletes all build folders whenever platformio.ini changes
(project checksum), and then every environment compiles the Arduino framework
again (about 2 min each). Edit platformio.ini as seldom as possible; the
firmware version is a build_src_flags entry, so a version bump only recompiles
the project sources.
"""
import argparse
import concurrent.futures as cf
import os
import re
import subprocess
import sys
import time

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
PIO = os.path.expanduser(r"~\.platformio\penv\Scripts\pio.exe") if os.name == "nt" else "pio"
LOGS = os.path.join(ROOT, ".pio", "build-logs")


def all_envs() -> list[str]:
    ini = open(os.path.join(ROOT, "platformio.ini"), encoding="utf-8").read()
    return re.findall(r"^\[env:([^\]]+)\]", ini, re.M)


def build(env: str, jobs: int, auto_clean: bool = True) -> dict:
    os.makedirs(LOGS, exist_ok=True)
    log = os.path.join(LOGS, env + ".log")
    t0 = time.monotonic()
    with open(log, "w", encoding="utf-8", errors="replace") as f:
        args = [PIO, "run", "-e", env, "-j", str(jobs)] + ([] if auto_clean else ["--disable-auto-clean"])
        rc = subprocess.run(args, cwd=ROOT, stdout=f, stderr=subprocess.STDOUT).returncode
    text = open(log, encoding="utf-8", errors="replace").read()
    ram = re.search(r"RAM:\s+\[[^\]]*\]\s+([\d.]+)%", text)
    flash = re.search(r"Flash:\s+\[[^\]]*\]\s+([\d.]+)%", text)
    errors = [l.strip() for l in text.splitlines() if " error:" in l or l.startswith("*** ")][:3]
    full = "FrameworkArduino" in text  # the framework was compiled again
    return {"env": env, "ok": rc == 0, "s": time.monotonic() - t0, "ram": ram.group(1) if ram else "-",
            "flash": flash.group(1) if flash else "-", "full": full, "errors": errors, "log": log}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-e", "--env", nargs="*", help="environments (default: all)")
    cpus = os.cpu_count() or 4
    ap.add_argument("--parallel", type=int, default=max(1, min(4, cpus // 4)), help="environments at the same time")
    ap.add_argument("--jobs", type=int, default=max(1, cpus // max(1, min(4, cpus // 4))),
                    help="compiler jobs per environment")
    a = ap.parse_args()
    envs = a.env or all_envs()
    unknown = [e for e in envs if e not in all_envs()]
    if unknown:
        print("unknown environment: " + ", ".join(unknown), file=sys.stderr)
        return 2
    print(f"{len(envs)} environments, {a.parallel} at a time, {a.jobs} jobs each; logs in {LOGS}")
    t0 = time.monotonic()
    results = []

    def done(r):
        results.append(r)
        print(f"  {'ok    ' if r['ok'] else 'FAILED'} {r['env']:<26} {r['s']:6.0f} s"
              f"{'  (full)' if r['full'] else ''}", flush=True)

    # The first environment alone: when platformio.ini changed, PlatformIO deletes
    # .pio/build at the start of a run. Several runs doing that at the same time
    # delete each other's files. The others then run with --disable-auto-clean.
    done(build(envs[0], os.cpu_count() or 4))
    with cf.ThreadPoolExecutor(max_workers=a.parallel) as ex:
        futs = {ex.submit(build, e, a.jobs, False): e for e in envs[1:]}
        for fut in cf.as_completed(futs):
            done(fut.result())
    print()
    print(f"{'environment':<26} {'result':<7} {'time':>7} {'RAM':>6} {'Flash':>6}")
    for r in sorted(results, key=lambda r: envs.index(r["env"])):
        print(f"{r['env']:<26} {'ok' if r['ok'] else 'FAILED':<7} {r['s']:6.0f}s {r['ram']:>5}% {r['flash']:>5}%")
        for e in r["errors"]:
            print(f"    {e}")
    failed = [r for r in results if not r["ok"]]
    print(f"\n{len(results) - len(failed)}/{len(results)} built in {time.monotonic() - t0:.0f} s"
          + (f"; failed: {', '.join(r['env'] for r in failed)} (see logs)" if failed else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
