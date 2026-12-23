import json, os, random, subprocess, time, urllib.request
import modal

app = modal.App("ink20-miner")
state = modal.Dict.from_name("ink20-state", create_if_missing=True)

image = (
    modal.Image.debian_slim(python_version="3.12")
    .apt_install("gcc", "make", "ca-certificates")
    .add_local_dir("ink20/native", remote_path="/opt/native", copy=True)
    .run_commands("cd /opt/native && make miner-avx2 && ./miner-avx2 selftest")
    .pip_install("eth-account")
)

RPC = "https://rpc-gel.inkonchain.com"
SERVER = "https://ink20.xyz"
FLEET = 16
CORES = 16
RUN_MINUTES = 15  # $3 cap: 16x16 cores x 0.25h x $0.047 = ~$3.01


def http_json(url, payload=None):
    req = urllib.request.Request(
        url,
        data=json.dumps(payload).encode() if payload else None,
        headers={"content-type": "application/json",
                 "user-agent": "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/120 Safari/537.36"},
    )
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.load(r)


def overview():
    return http_json(SERVER + "/api/overview")


def context(addr):
    return http_json(f"{SERVER}/api/mine-context/{addr}?tick=INKS")


def rpc(method, params):
    out = http_json(RPC, {"jsonrpc": "2.0", "id": 1, "method": method, "params": params})
    if "error" in out:
        raise RuntimeError(str(out["error"]))
    return out["result"]


def balance_wei(addr):
    return int(rpc("eth_getBalance", [addr, "latest"]), 16)


@app.function(image=image, cpu=0.125, memory=256, timeout=300)
def setup_wallets(n: int = FLEET):
    from eth_account import Account
    wallets = state.get("wallets")
    if not wallets:
        wallets = []
        for _ in range(n):
            acct = Account.create()
            wallets.append({"address": acct.address, "pk": acct.key.hex()})
        state["wallets"] = wallets
    addrs = [w["address"] for w in wallets]
    print("WALLETS=" + json.dumps(addrs), flush=True)
    return addrs


def submit(pk, addr, ctx, hits):
    from eth_account import Account
    hits = sorted(hits)[:4]
    cnonce = "".join(f"{h:08x}" for h in hits)
    ascii_data = ('data:,{"p":"ink-20","op":"mint","tick":"INKS","amt":"%s",'
                  '"anchor":%s,"cnonce":"%s"}' % (ctx["lotLimit"], ctx["anchorBlockNumber"], cnonce))
    nonce = int(rpc("eth_getTransactionCount", [addr, "pending"]), 16)
    gas_price = int(rpc("eth_gasPrice", []), 16)
    if gas_price > 5_000_000_000:
        print("gas too high", gas_price, flush=True)
        return None
    tx = {
        "to": addr, "value": 0, "data": "0x" + ascii_data.encode().hex(),
        "gas": 60000, "gasPrice": gas_price, "nonce": nonce, "chainId": 57073,
    }
    signed = Account.sign_transaction(tx, pk)
    tx_hash = rpc("eth_sendRawTransaction", ["0x" + signed.raw_transaction.hex()])
    print("BROADCAST", tx_hash, flush=True)
    for _ in range(60):
        receipt = rpc("eth_getTransactionReceipt", [tx_hash])
        if receipt:
            print("RECEIPT block", int(receipt["blockNumber"], 16), receipt["status"], flush=True)
            return tx_hash
        time.sleep(1)
    return tx_hash


@app.function(image=image, cpu=CORES, memory=1024, timeout=RUN_MINUTES * 60 + 600,
              max_containers=FLEET)
def mine_one(idx: int):
    wallet = state["wallets"][idx]
    pk = wallet["pk"]
    if not pk.startswith("0x"):
        pk = "0x" + pk
    addr = wallet["address"]
    deadline = time.time() + RUN_MINUTES * 60
    engine = "16" if "avx512f" in open("/proc/cpuinfo").read() else "8"
    print(f"[{idx}] {addr} engine={engine}", flush=True)
    while time.time() < deadline:
        try:
            ctx = context(addr)
        except Exception as e:
            print(f"[{idx}] context error {e}", flush=True)
            time.sleep(5)
            continue
        if not ctx.get("mintOpen") or ctx.get("exhausted"):
            print(f"[{idx}] mint closed", flush=True)
            time.sleep(10)
            continue
        if not ctx.get("anchorReady", True):
            time.sleep(1.2)
            continue
        cmd = [
            "/opt/native/miner-avx2", "mine",
            "--deploy-tx", ctx["deployTxHash"],
            "--deploy-block", ctx["deployBlockHash"],
            "--anchor-block", ctx["anchorBlockHash"],
            "--miner", addr,
            "--seq", str(ctx["minerMintSeq"]),
            "--threshold", str(ctx["targetThreshold"]),
            "--start", str(random.getrandbits(31)),
            "--count", "0",
            "--threads", str(CORES),
            "--engine", engine,
        ]
        hits = []
        remaining = max(30, int(deadline - time.time()))
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, text=True)
        try:
            for line in proc.stdout:
                print(f"[{idx}]", line.strip(), flush=True)
                parts = line.split()
                if len(parts) == 3 and parts[0] == "HIT":
                    nonce = int(parts[1])
                    if nonce not in hits:
                        hits.append(nonce)
                    if len(hits) >= 4:
                        break
                if time.time() > deadline:
                    break
        finally:
            proc.kill()
        if len(hits) < 4:
            continue
        # Re-check context freshness before broadcast
        latest = context(addr)
        if (not latest.get("mintOpen") or latest["minerMintSeq"] != ctx["minerMintSeq"]
                or latest["anchorBlockNumber"] - ctx["anchorBlockNumber"] >= int(latest.get("anchorDrift", 180))):
            print(f"[{idx}] context stale, re-mine", flush=True)
            continue
        try:
            submit(pk, addr, ctx, hits)
        except Exception as e:
            print(f"[{idx}] submit error {e}", flush=True)
            time.sleep(3)
    print(f"[{idx}] done", flush=True)


@app.function(image=image, cpu=0.125, memory=256, timeout=300,
              schedule=modal.Period(minutes=1))
def watcher():
    try:
        return _watcher()
    except Exception as e:
        print("watcher error", repr(e), flush=True)
        return f"error {e!r}"


def _watcher():
    if state.get("started"):
        return "already started"
    wallets = state.get("wallets")
    if not wallets:
        return "no wallets yet"
    if not overview()["token"].get("mintOpen"):
        return "mint closed"
    funded = [w for w in wallets if balance_wei(w["address"]) > 0]
    if len(funded) < len(wallets):
        return f"waiting funding {len(funded)}/{len(wallets)}"
    state["started"] = True
    for i in range(len(wallets)):
        mine_one.spawn(i)
    return f"spawned {len(wallets)} miners"


@app.local_entrypoint()
def main():
    addrs = setup_wallets.remote()
    print("WALLETS=" + json.dumps(addrs))
