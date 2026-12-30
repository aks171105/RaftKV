import random
import sys
from cluster import ALL, PROJECT, cli, compose, kill, name, run, stable, start, status


def read(value):
    result = cli("get", "probe")
    assert result.endswith("value="+value), result


def integration():
    l = stable()
    print("stable", l)
    f = min(ALL-{l["id"]})
    assert "NOT_LEADER" in cli("put", "probe", "bad", direct=f, check=False)
    for v in ("initial", "update", "update"):
        cli("put", "probe", v)
        read(v)
    cli("delete", "probe")
    assert "KEY_NOT_FOUND" in cli("get", "probe", check=False)
    cli("put", "probe", "safe")
    stable()
    compose("restart", f"n{f}")
    stable()
    read("safe")
    print("PASS integration, follower refusal, ordered operations, restart")


def crash(i, value):
    before = stable()
    kill(i)
    try:
        elected = stable(ALL-{i})
        if i == before["id"]:
            assert elected["term"] > before["term"]
        read(value)
        cli("put", "probe", value+"x")
        read(value+"x")
    finally:
        start(i)
    stable()
    read(value+"x")
    print("PASS crash", i, before["id"], elected["id"])
    return value+"x"


def partition():
    old = stable()
    i = old["id"]
    network = PROJECT+"_peers"
    run("network", "disconnect", network, name(i))
    try:
        for op in [("put", "probe", "minority"), ("get", "probe")]:
            result = cli(*op, direct=i, check=False)
            assert "DEADLINE_EXCEEDED" in result, result
        isolated = status()[i]
        assert isolated["last"] > old["last"] and isolated["commit"] == old["commit"]
        new = stable(ALL-{i})
        assert new["term"] > old["term"]
        cli("put", "probe", "majority", direct=new["id"])
        assert cli("get", "probe", direct=new["id"]).endswith("value=majority")
        print("isolated", isolated, "majority", new)
    finally:
        run("network", "connect", "--ip", f"172.29.30.{10+i}", network, name(i))
    stable()
    read("majority")
    print("PASS isolation, read refusal, suffix reconciliation")


def faults():
    leader = stable()["id"]
    value = crash(min(ALL-{leader}), "safe")
    crash(stable()["id"], value)
    partition()
    i = stable()["id"]
    others = ALL-{i}
    kill(*others)
    try:
        assert "DEADLINE_EXCEEDED" in cli("put", "uncertain", "x", direct=i, check=False)
        assert status()[i]["last"] > status()[i]["commit"]
        kill(i)
    finally:
        start(*ALL)
    stable()
    read("majority")
    print("PASS quorum loss and restart with pending suffix")
    cli("put", "another", "persist")
    stable()
    kill(*ALL)
    start(*ALL)
    print("recovered", stable())
    read("majority")
    assert cli("get", "another").endswith("value=persist")
    print("PASS full crash")
    rng = random.Random(3721)
    print("seed 3721")
    value = "majority"
    for _ in range(3):
        value = crash(rng.randint(1, 3), value)


if __name__ == "__main__":
    try:
        integration()
        if "--integration" not in sys.argv:
            faults()
    finally:
        start(*ALL)
