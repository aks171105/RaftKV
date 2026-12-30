"""Windows/Linux Docker CLI helpers for the isolated three-node test project."""
import json
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROJECT = "raftkvtest"
ALL = {1, 2, 3}


def run(*args, check=True, timeout=35):
    p = subprocess.run(["docker", *map(str, args)], cwd=ROOT, capture_output=True,
                       text=True, timeout=timeout)
    if check and p.returncode:
        raise RuntimeError((args, p.stdout, p.stderr))
    return p.stdout.strip()


def compose(*args):
    return run("compose", "-p", PROJECT, *args)


def name(i):
    return f"{PROJECT}-n{i}-1"


def cli(*args, direct=0, check=True):
    return run("exec", "-e", f"DIRECT={direct}", PROJECT+"-tools-1",
               "raftkv_client", *args, check=check, timeout=8)


def status():
    return {s["id"]: s for s in map(json.loads, cli("status", check=False).splitlines())}


def stable(ids=ALL, timeout=25):
    end = time.monotonic()+timeout
    while time.monotonic() < end:
        nodes = status()
        if ids <= nodes.keys():
            group = [nodes[i] for i in ids]
            leaders = [s for s in group if s["role"] == "LEADER"]
            if len(leaders) == 1:
                l = leaders[0]
                if l["commit"] and all(
                    s["leader"] == l["id"] and s["term"] == l["term"]
                    and s["last"] == s["applied"] == s["commit"] == l["commit"]
                    and s["digest"] == l["digest"] for s in group):
                    return l
        time.sleep(.12)
    raise RuntimeError(("no convergence", nodes))


def kill(*ids):
    run("kill", *(name(i) for i in ids))


def start(*ids):
    run("start", *(name(i) for i in ids))


if __name__ == "__main__":
    print(json.dumps(status(), indent=2))
