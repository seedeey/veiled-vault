import json, os, subprocess, time, urllib.request
import modal

app = modal.App("ink20-miner")
state = modal.Dict.from_name("ink20-state", create_if_missing=True)

image = (
    modal.Image.debian_slim(python_version="3.12")
    .apt_install("git", "curl", "ca-certificates")
    .run_commands(
        "curl -fsSL https://deb.nodesource.com/setup_20.x | bash -",
        "apt-get install -y nodejs",
        "git clone --depth 1 https://github.com/Flash-ware/ink20-cli.git /opt/ink20",
        "cd /opt/ink20/ink20-cli && npm install --silent",
    )
    .pip_install("eth-account")
)

RPC = "https://rpc-gel.inkonchain.com"
OVERVIEW = "https://ink20.xyz/api/overview"
FLEET = 16          # containers / wallets
CORES = 16          # physical cores per container
RUN_MINUTES = 15    # budget guard $3: 16x16 cores x 0.25h x $0.047 = ~$3.01


def overview():
    with urllib.request.urlopen(OVERVIEW, timeout=15) as r:
        return json.load(r)


def balance_wei(addr):
    req = urllib.request.Request(
        RPC,
        data=json.dumps({"jsonrpc": "2.0", "id": 1, "method": "eth_getBalance",
                         "params": [addr, "latest"]}).encode(),
        headers={"content-type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=15) as r:
        return int(json.load(r)["result"], 16)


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


@app.function(image=image, cpu=CORES, memory=1024, timeout=RUN_MINUTES * 60 + 600,
              max_containers=FLEET)
def mine_one(idx: int):
    wallets = state["wallets"]
    pk = wallets[idx]["pk"]
    if not pk.startswith("0x"):
        pk = "0x" + pk
    env = dict(os.environ)
    env.update({
        "INK20_PRIVATE_KEY": pk,
        "INK20_RPC_URL": RPC,
        "INK20_SERVER_URL": "https://ink20.xyz",
        "INK20_THREADS": str(CORES),
        "INK20_MAX_GWEI": "5",
    })
    deadline = time.time() + RUN_MINUTES * 60
    while time.time() < deadline:
        try:
            ov = overview()
            if not ov["token"].get("mintOpen"):
                print(f"[{idx}] waiting mintOpen", flush=True)
                time.sleep(10)
                continue
        except Exception as e:
            print(f"[{idx}] overview error {e}", flush=True)
            time.sleep(10)
            continue
        remaining = max(60, int(deadline - time.time()))
        print(f"[{idx}] mining, {remaining}s left", flush=True)
        try:
            subprocess.run(
                ["node", "./src/cli.mjs", "mine:loop"],
                cwd="/opt/ink20/ink20-cli", env=env, timeout=remaining,
            )
        except subprocess.TimeoutExpired:
            break
        time.sleep(5)
    print(f"[{idx}] done", flush=True)


@app.function(image=image, cpu=0.125, memory=256, timeout=300,
              schedule=modal.Period(minutes=1))
def watcher():
    if state.get("started"):
        return "already started"
    wallets = state.get("wallets")
    if not wallets:
        return "no wallets yet"
    ov = overview()
    if not ov["token"].get("mintOpen"):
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
