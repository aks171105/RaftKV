"""Smoke test the separate five-voter Compose project."""
import json
import time
from cluster import run


def call(*args):
    return run("compose", "-f", "five.yaml", "exec", "-T", "tools", "raftkv_client", *args)


def wait_ready():
    end = time.monotonic()+30
    while time.monotonic() < end:
        rows = list(map(json.loads, call("status").splitlines()))
        leaders = [r for r in rows if r["role"] == "LEADER"]
        if (len(rows) == 5 and len(leaders) == 1
                and all(r["leader"] == leaders[0]["id"] and r["term"] == leaders[0]["term"]
                        and r["commit"] == r["last"] == r["applied"] == leaders[0]["commit"]
                        and r["digest"] == leaders[0]["digest"] for r in rows)):
            print(rows)
            return
        time.sleep(.2)
    raise RuntimeError("five voters did not converge")


if __name__ == "__main__":
    wait_ready()
    print(call("put", "five-test", "verified"))
    result = call("get", "five-test")
    print(result)
    assert result.endswith("value=verified")
    print(call("delete", "five-test"))
    wait_ready()
