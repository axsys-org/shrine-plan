# Shrine DigitalOcean Testnet & Test Orchestration Runbook

This runbook documents building immutable Linux x86-64 releases, day-zero ops Shrine bootstrap, native DigitalOcean host provisioning, running distributed Shrine tests, compatible release upgrades, cold checkpoint/restore, known limitations, costs, and cleanup.

---

## 1. Prerequisites

- **Build machine / CI (`x86_64-linux`):** Nix (flakes enabled), `zstd`, `patchelf`, `openssl`, `python3`. (Also automated in `.github/workflows/release-linux.yml`.)
- **Operator workstation:** `python3` (stdlib only), `ssh`, `scp`, `openssl`.
- **DigitalOcean account (live runs only):**
  - Scoped Personal Access Token limited to **Droplets (`create`, `read`, `update`, `delete`)**, **Actions (`read`)**, and **Tags (`create`, `read`)** within a dedicated testnet project.
  - One registered SSH recovery key ID/fingerprint.
  - Explicit test budget (see Section 8).

---

## 2. Building & Signing an Immutable Linux Release

Generate an Ed25519 release signing keypair once and store the private key securely off-host:

```sh
openssl genpkey -algorithm ED25519 -out release-signing.key.pem
openssl pkey -in release-signing.key.pem -pubout -out release-signing.pub.pem
```

Build the deterministic portable Linux x86-64 release archive on a Linux host (or trigger `.github/workflows/release-linux.yml`):

```sh
python3 x/build-release-linux \
  --label testnet-v0.1.0 \
  --sign-key release-signing.key.pem \
  --output-dir dist
```

This produces:
- `dist/shrine-linux-amd64-<short-digest>.tar.zst` (bundles `bin/wisp`, `bin/scry`, `lib/`, `bin/shrine-{launch,mint,ctl}`, pre-staged `genesis/template/arena.dat`, frozen `src/` & `extras/mounts/`, `systemd/shrine@.service`, `manifest.json`, `manifest.sig`, `install.sh`)
- `dist/shrine-linux-amd64-<short-digest>.tar.zst.sha256`
- `dist/manifest.json` & `dist/manifest.sig`

Publish the `.tar.zst` to an HTTPS artifact store (e.g., GitHub Releases) and record:
1. `RELEASE_URL`
2. `RELEASE_SHA256` (from `.sha256`)
3. `RELEASE_ID` (from `manifest.json`, `sha256:...`)

Never deploy a mutable `latest` reference; both `install.sh` and `ops_control` reject unpinned releases.

---

## 3. Day-Zero Bootstrap (Initial Ops Shrine)

Preview the generated `cloud-init` and Droplet payload first (no cloud calls, zero secrets):

```sh
python3 x/do-bootstrap \
  --dry-run \
  --release-url "$RELEASE_URL" \
  --release-sha256 "$RELEASE_SHA256" \
  --release-pubkey release-signing.pub.pem \
  --ssh-key-id "$DO_SSH_KEY_ID" \
  --region nyc3 \
  --size s-2vcpu-2gb
```

Provision the initial ops Droplet:

```sh
export DO_TOKEN="<scoped-do-token>"
python3 x/do-bootstrap \
  --release-url "$RELEASE_URL" \
  --release-sha256 "$RELEASE_SHA256" \
  --release-pubkey release-signing.pub.pem \
  --ssh-key-id "$DO_SSH_KEY_ID" \
  --region nyc3 \
  --size s-2vcpu-2gb
```

What `x/do-bootstrap` enforces:
- `cloud-init` contains **zero secrets** (no `DO_TOKEN`, no private keys), configures `ufw` to allow only `22/tcp` and `39461/udp` (denying external `8130/tcp`), and blocks link-local metadata (`169.254.169.254`) for non-root UIDs via `iptables`.
- After cloud-init completes, `DO_TOKEN` is delivered strictly over SSH stdin to `/etc/shrine/secrets/do-token` (`0600 shrine:shrine`), outside `snap/arena.dat`, and `shrine@ops.service` is started as unprivileged user `shrine`.

Open an SSH tunnel to the ops Shrine's loopback HTTP API:

```sh
ssh -N -L 8130:127.0.0.1:8130 root@<OPS_IP>
```

---

## 4. Native Fleet Operations (`x/shrine-ops`)

All routine operations go through the ops Shrine's native `/ops/api/*` and `/runs/api/*` endpoints (backed by `/<self>/ops/...` and the `/<self>/io/do` + `/<self>/out/do` outbox foot):

```sh
# 1. Register the DigitalOcean provider binding
python3 x/shrine-ops register-provider \
  --id do-primary \
  --api-base https://api.digitalocean.com/v2 \
  --region nyc3 \
  --ssh-keys "$DO_SSH_KEY_ID"

# 2. Register the pinned verified release
python3 x/shrine-ops register-release \
  --id "$RELEASE_ID" \
  --digest "sha256:$RELEASE_SHA256" \
  --url "$RELEASE_URL" \
  --label testnet-v0.1.0

# 3. Provision a second host natively through Shrine's DO foot
python3 x/shrine-ops provision \
  --host-id worker-1 \
  --provider-id do-primary \
  --region nyc3 \
  --size s-2vcpu-2gb \
  --release-id "$RELEASE_ID" \
  --controller-id "$OPS_NODE_ID" \
  --controller-key "$OPS_MESA_PUBKEY_HEX" \
  --controller-host "$OPS_IP" \
  --release-url "$RELEASE_URL" \
  --release-sha256 "$RELEASE_SHA256"

# 4. Inspect desired state, provider observations, enrolment, and heartbeats
python3 x/shrine-ops state

# 5. Reboot a tracked host via DigitalOcean API
python3 x/shrine-ops reboot --host-id worker-1

# 6. Explicitly decommission a tracked host (requires exact external_id)
python3 x/shrine-ops decommission \
  --host-id worker-1 \
  --confirm-external-id "<DROPLET_ID>"
```

---

## 5. Running Test Suites

### Tier 1: Mocked / Loopback Suite (Zero Cost, CI-safe)

Exercises the real `ops_control`, `do_provider` (`Fetch` op 83), `ops_agent`, and `test_orch` mounts against a local mock DigitalOcean API server with deterministic fault injection (HTTP 202 polling, 429 `Retry-After`, 5xx/timeout ambiguous create reconciliation without duplicate Droplets, pagination, foreign-Droplet destroy refusal, controller crash recovery mid-operation, expired/reused/wrong-release enrolment rejection, incompatible release rejection, and cold checkpoint/restore preserving `mesa/mark`):

```sh
python3 x/do-orchestration-test.py
```

### Tier 2: Live DigitalOcean Test Runs

Start and track a native test run under `/<self>/ops/runs/<run-id>`:

```sh
python3 x/shrine-ops start-run \
  --suite mesa-two-node-v1 \
  --release-id "$RELEASE_ID" \
  --provider-id do-primary \
  --region nyc3 \
  --size s-2vcpu-2gb \
  --hosts 2 \
  --ttl 1800

python3 x/shrine-ops runs
```

---

## 6. Upgrades, Cold Checkpoints & Manual Recovery

### Inspecting Service & Logs on Any Host

```sh
ssh root@<HOST_IP>
journalctl -u shrine@ops.service -n 200 --no-pager
/opt/shrine/current/bin/shrine-ctl status
```

### Compatible Native Release Upgrade

1. Install the new verified release archive into `/opt/shrine/releases/<new-digest>` using `install.sh` (verify digest + `manifest.sig`).
2. Check persistence & ABI compatibility **before** touching the running arena:
   ```sh
   /opt/shrine/current/bin/shrine-ctl verify-compat /opt/shrine/releases/<new-digest>
   ```
3. Run the quiesced upgrade (stops service, creates verified pre-upgrade cold checkpoint with `scry` root hash, atomically switches `/opt/shrine/current`, restarts service):
   ```sh
   /opt/shrine/current/bin/shrine-ctl upgrade /opt/shrine/releases/<new-digest>
   ```
   Incompatible `persistence_format`, `runtime_abi`, or `sovereign_shape` combinations are rejected before opening `snap/arena.dat`.

### Quiesced Cold Checkpoint & Encrypted Off-Host Backup

```sh
/opt/shrine/current/bin/shrine-ctl checkpoint --output /tmp/ops-ckpt.tar.gz
# Encrypt before transferring off-host
openssl enc -aes-256-cbc -pbkdf2 -salt -in /tmp/ops-ckpt.tar.gz -out ops-ckpt.tar.gz.enc
```

Back up Mesa identity material (`instances/<node>/mesa/{ring*,mark}`) separately in an encrypted identity bundle.

### Cold Restore (Preserving `mesa/mark` Continuity)

```sh
/opt/shrine/current/bin/shrine-ctl restore /tmp/ops-ckpt.tar.gz
```

`shrine-ctl restore`:
1. Verifies `arena.dat` SHA-256, `scry snap root`, node identity, and release compatibility.
2. Replaces **only** `snap/arena.dat` and `world.json` (`state: "ready"`), **never** rerunning genesis and **never** rolling back `mesa/{ring*,mark}`.
3. On restart, `mesa_wire/resumed` detects `world.local.top < mark.top` and increments `rift`, guaranteeing monotonic published stamps so peers accept the restored Shrine without replay rejection.

### Recreating the Ops Shrine Without a Running Controller

```sh
python3 x/do-bootstrap \
  --release-url "$RELEASE_URL" \
  --release-sha256 "$RELEASE_SHA256" \
  --release-pubkey release-signing.pub.pem \
  --ssh-key-id "$DO_SSH_KEY_ID" \
  --restore ops-ckpt.tar.gz \
  --identity-bundle mesa-identity.tar.gz
```

---

## 7. Known Limitations (Testnet Milestone 1)

- **Single provider (`digitalocean`)** and **1 Shrine instance per host**; multi-instance placement and multi-cloud bindings are deferred behind the provider-neutral outbox schema.
- **No hot runtime swap:** Saved worlds resume their captured service closure; breaking `persistence_format` / `sovereign_shape` changes require explicit migration or cold re-seed.
- **Cold quiesced checkpoints only:** Live DigitalOcean disk snapshots alone are not application-consistent; always use `shrine-ctl checkpoint`.
- **No automated cross-host failover or live migration:** Requires single-writer fencing (explicitly out of scope for milestone 1).
- **Trusted testnet boundary:** `http_foot` binds TCP without native TLS; operator HTTP/MCP access must stay behind `ufw` + SSH port forwarding.

---

## 8. Costs & Cleanup

- **Expected cost:** `s-2vcpu-2gb` in `nyc3` is ~\$12/month (~\$0.018/hour). A 2-host test run lasting 30 minutes costs ~\$0.02; a continuously running 1-ops + 1-worker testnet costs ~\$24/month.
- **Powering off a Droplet does NOT stop DigitalOcean billing.** Always destroy test Droplets via `x/shrine-ops decommission` or `x/do-cleanup`.
- **Emergency out-of-band cleanup** (lists first; requires `--confirm-destroy`):
  ```sh
  export DO_TOKEN="<scoped-do-token>"
  python3 x/do-cleanup --tag shrine-testnet                    # dry-run list of worker/test Droplets
  python3 x/do-cleanup --tag shrine-testnet --confirm-destroy  # destroy listed worker/test Droplets
  python3 x/do-cleanup --tag shrine-testnet --include-ops --confirm-destroy  # full teardown
  ```
