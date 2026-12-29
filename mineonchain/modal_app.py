import json, random, subprocess, time, urllib.request, urllib.error
import modal

app = modal.App("mineonchain-miner")
state = modal.Dict.from_name("mineonchain-state", create_if_missing=True)

image = (
    modal.Image.debian_slim(python_version="3.12")
    .apt_install("gcc", "ca-certificates")
    .add_local_dir("mineonchain/native", remote_path="/opt/native", copy=True)
    .run_commands("gcc -O3 -march=x86-64-v2 -o /opt/miner /opt/native/miner.c -lpthread")
)

EGGS = [970, 979]
DEADLINE_EPOCH = 1798620478  # 2026-12-30 ~08:47 UTC, 24h test window
# Cost guard: cpu=2 physical cores ($0.047/core-h) + 0.5GiB ($0.008/GiB-h)
# = $0.098/h. Cumulative in-function runtime budget 16000s ~= $0.436,
# leaving margin under the $0.50 hard cap for startup overhead.
RUNTIME_BUDGET_SEC = 16000
MAX_SHARES = 23
UA = ("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36")


def api(path, body, egg):
    req = urllib.request.Request(
        "https://mineonchain.pro" + path,
        data=json.dumps(body).encode(),
        headers={"content-type": "application/json",
                 "referer": f"https://mineonchain.pro/m/{egg}",
                 "origin": "https://mineonchain.pro",
                 "user-agent": UA})
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.load(r)


def egg_info(egg):
    req = urllib.request.Request(f"https://mineonchain.pro/api/egg/{egg}",
                                 headers={"user-agent": UA})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return json.load(r)
    except Exception as e:
        return {"error": str(e)}


def mine_egg(egg, time_budget):
    info = egg_info(egg)
    if info.get("error") or info.get("status") != "live":
        print(f"egg {egg} not live: {info.get('error') or info.get('status')}", flush=True)
        return 0
    try:
        job = api("/api/job", {"egg": egg}, egg)
    except Exception as e:
        print(f"egg {egg} job error {e}", flush=True)
        return 0
    closes_in = job["closesAt"] / 1000 - time.time()
    if closes_in < 15:
        print(f"egg {egg} block {job['height']} closes in {closes_in:.0f}s, skip", flush=True)
        return 0
    budget = max(5, min(time_budget, closes_in - 5))
    start = random.getrandbits(48)
    t0 = time.time()
    try:
        out = subprocess.check_output(
            ["/opt/miner", job["seed"], str(egg), job["target"],
             str(MAX_SHARES), str(start), "4"],
            text=True, timeout=budget)
    except subprocess.TimeoutExpired as e:
        out = (e.output or b"").decode() if isinstance(e.output, bytes) else (e.output or "")
        print(f"egg {egg} miner timeout after {budget:.0f}s", flush=True)
    elapsed = max(0.1, time.time() - t0)
    nonces = [l.strip() for l in out.splitlines() if len(l.strip()) == 16]
    hashes = 0
    for l in out.splitlines():
        if l.startswith("HASHES"):
            hashes = int(l.split()[1])
    hps = int(hashes / elapsed) if hashes else 0
    accepted = 0
    for i in range(0, len(nonces), 12):
        batch = nonces[i:i + 12]
        try:
            resp = api("/api/share",
                       {"egg": egg, "height": job["height"], "nonces": batch,
                        "hps": hps, "threads": 4}, egg)
            accepted += resp.get("accepted", 0)
            print(f"egg {egg} block {job['height']} batch accepted "
                  f"{resp.get('accepted')}/{len(batch)} blockShares "
                  f"{resp.get('blockShares')}/{resp.get('maxShares')} "
                  f"capped={resp.get('capped')}", flush=True)
        except Exception as e:
            print(f"egg {egg} share error {e}", flush=True)
            break
    print(f"egg {egg} done shares={len(nonces)} accepted={accepted} "
          f"hashes={hashes} hps={hps} elapsed={elapsed:.1f}s "
          f"balance={int(info.get('balance', 0)) / 1e18:.2f} MINE", flush=True)
    return accepted


@app.function(image=image, cpu=2, memory=512, timeout=180,
              schedule=modal.Period(minutes=3), max_containers=1)
def mine_once():
    t0 = time.time()
    if t0 > DEADLINE_EPOCH:
        print("deadline passed, idle", flush=True)
        return "deadline"
    used = state.get("runtime_sec", 0)
    if used > RUNTIME_BUDGET_SEC:
        print(f"runtime budget exhausted {used:.0f}s, idle", flush=True)
        return "budget"
    total = 0
    for egg in EGGS:
        # ~35s per egg worst case keeps a run near 75s; typical is far less
        total += mine_egg(egg, 35)
    elapsed = time.time() - t0
    state["runtime_sec"] = used + elapsed
    runs = state.get("runs", 0) + 1
    state["runs"] = runs
    est = (used + elapsed) * 0.098 / 3600
    print(f"run {runs} accepted={total} elapsed={elapsed:.1f}s "
          f"cumulative={used + elapsed:.0f}s est_spend=${est:.3f}", flush=True)
    return total


@app.local_entrypoint()
def main():
    print("immediate run:", mine_once.remote())
