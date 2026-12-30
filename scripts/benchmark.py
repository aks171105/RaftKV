import datetime
import json
import re
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from math import ceil
from cluster import ALL, PROJECT, ROOT, cli, kill, run, stable, start

RAW = ROOT/"benchmarks"/"raw"
RAW.mkdir(parents=True, exist_ok=True)


def save(kind, row):
    row.update(date=datetime.datetime.now().astimezone().isoformat(),
               sha=subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
               nodes=3)
    with (RAW/(kind+".jsonl")).open("a") as f:
        print(json.dumps(row), file=f)
    print(row, flush=True)


def failover(trial):
    row = dict(trial=trial, failed=0, timeouts=0, probes=[], ok=False)
    old = stable()
    i = old["id"]
    row.update(old=i, previous_term=old["term"])
    cli("put", "availability", "before")
    stable()

    def inject():
        row["start_ns"] = time.monotonic_ns()
        kill(i)
        row["kill_ms"] = elapsed()

    def elapsed():
        return (time.monotonic_ns()-row["start_ns"])/1e6

    try:
        with ThreadPoolExecutor(1) as pool:
            job = pool.submit(inject)
            while "start_ns" not in row:
                time.sleep(.001)
            for seq in range(50):
                result = cli("put", "availability", f"t{trial}-{seq}", check=False)
                ms = elapsed()
                row["probes"].append([ms, result])
                m = re.match(r"SUCCESS leader=(\d+)", result)
                if m and int(m[1]) != i:
                    job.result()
                    new = stable(ALL-{i})
                    assert new["id"] == int(m[1]) and new["term"] > old["term"]
                    row.update(ms=ms, new=new["id"], term=new["term"], ok=True)
                    break
                if not m:
                    row["failed"] += 1
                    row["timeouts"] += int("DEADLINE_EXCEEDED" in result)
                if ms > 15000:
                    break
    except Exception as e:
        row["error"] = str(e)
    finally:
        save("failover", row)
        start(i)
        stable()


def throughput(trial, scenario, reads, keys):
    cfg = dict(THREADS=4, READS=reads, KEYS=keys, BYTES=128, SEED=42+trial,
               SECONDS_RUN=20, WARM=3, DEADLINE=1800, COUNT=0)
    args = [item for k, v in cfg.items() for item in ("-e", f"{k}={v}")]
    before = stable()
    metrics = json.loads(run("exec", *args, PROJECT+"-tools-1", "raftkv_bench", timeout=120))
    after = stable()
    hits, misses = [after[k]-before[k] for k in ("hits", "misses")]
    save("throughput", dict(trial=trial, scenario=scenario, config=cfg, **metrics,
                             hits=hits, misses=misses, term=after["term"],
                             committed=after["commit"]-before["commit"]))


def summary():
    for kind in ("failover", "throughput"):
        path = RAW/(kind+".jsonl")
        if not path.exists():
            continue
        groups = {}
        for line in path.read_text().splitlines():
            r = json.loads(line)
            groups.setdefault((r["sha"], r.get("scenario", kind)), []).append(r)
        for key, rows in groups.items():
            values = sorted(r.get("ms", r.get("ops")) for r in rows if r.get("ok", True))
            print(key, "trials", len(rows), "unsuccessful", len(rows)-len(values),
                  "failed requests", sum(r["failed"] for r in rows))
            if values:
                print("min median mean p95 max", values[0], statistics.median(values),
                      statistics.mean(values), values[ceil(.95*len(values))-1], values[-1])


if __name__ == "__main__":
    if "failover" in sys.argv:
        for t in range(10):
            failover(t+1)
    if "throughput" in sys.argv:
        for t in range(3):
            for workload in [("write", 0, 256), ("read", 100, 256), ("mixed", 50, 256), ("hot", 90, 16)]:
                throughput(t+1, *workload)
    summary()
