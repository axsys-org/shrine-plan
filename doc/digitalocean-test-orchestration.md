# Specification: Shrine Native DigitalOcean Ops & Test Orchestration Layer

**Status:** Approved specification (baseline `ax/main` @ `ef9d5788`, `enki` rev `b09b766c`)  
**Scope:** Native Shrine testnet ops orchestration and multi-node test runner on DigitalOcean Linux x86-64 hosts, built directly on Shrine's Foil 1.0 runtime, Helm outbox cards, native `Fetch` (op 83), Mesa encrypted UDP transport, and GC3 orthopersistence.

**Guiding Principle:** Shrine administers Shrine. All desired fleet state, provisioning operations, enrolment authorization, test-run lifecycles, and audit logs live inside an ops Shrine's persistent namespace (`/<self>/ops/...`). External tooling is strictly limited to: (1) deterministic release build/packaging, (2) a minimal day-zero seed script + `cloud-init`/`systemd` substrate, and (3) documented out-of-band manual recovery.

---

## 1. Repository Grounding

This design maps every requirement from the testnet brief onto existing Shrine primitives:

| Capability | Existing Primitive in Shrine | Codebase Location | Constraints / Seams |
| :--- | :--- | :--- | :--- |
| **Native Runtime & Arena** | `enki` (`wisp` + `scry`), single GC3 orthopersistent `snap/arena.dat`, `Save (pin (eden/resume ...))` | `flake.nix`, `src/foil/stdlib/runtime/eden.foil` | Fixed virtual-address window on Linux can collide with ASLR (`native address window 0x... is unavailable`, see `x/test_runner.py`). Saved worlds capture service/compiler code and do **not** hot-swap core runtime (`MOUNTS.md`). |
| **Pre-staged Boot** | `stage_repl` -> `stage_modules` -> `stage_library` producing a reusable `arena.dat` template | `x/stage-lib`, `x/test_runner.py` | Shipping a pre-staged genesis `arena.dat` inside the release artifact avoids cold compilation on cheap VPSs and removes all compiler/Nix host requirements. |
| **Outbound HTTPS/JSON** | Native Foil builtin `Fetch` (enki op 83, libcurl, non-blocking per actor) + `stdlib/json` | `src/reaver/foil-builtins.rvr`, `src/reaver/http-client.rvr`, `src/foil/tests/native_io.foil` | Stable error taxonomy (`0=bad-url`..`7=protocol`), buffered response cap, one in-flight `Fetch` per actor. |
| **Durable Commit-Before-Effect** | Helm outbox cards (`/<self>/out/<foot>/<epoch>/<seq>`) + `foot_command/retire` | `src/foil/stdlib/runtime/helm.foil`, `src/foil/tests/outbox.foil` | Pure hands emit outbound cards committed atomically via `Save` before the foot receives `feet/fact`. On restart, `helm/enroll_with` immediately re-delivers unretired outbox cards via `boot_fact`. |
| **Peer Identity & Encrypted Mesh** | `x/mint` (32-byte Ed25519 `ring` -> 128-bit `0x...` identity via `MesaName`), `mesa` mount (`/io/mesa`, `/our/<peer>`, `/knock`) | `x/mint`, `src/foil/stdlib/runtime/mesa_wire.foil`, `extras/mounts/mesa/mesa_peers.foil` | Per-peer pages under `/<A>/our/<B>` are path-sealed & encrypted by `libmesa`. `io/mesa/{ring,ring.manifest,ring.authority,mark}` live outside `snap/arena.dat` and **must survive snapshot restore** so `mesa_wire/resumed` increments `rift`. |
| **Crypto & Timing Primitives** | `Ed25519PublicKey/Sign/Verify`, `Sha256`, `Blake3`, `HmacSha256`, `Entropy`, `Now` (ns), `Sleep` | `src/reaver/foil-builtins.rvr` | Used for signed release manifests, single-use enrolment tokens, and deterministic backoff with jitter. |
| **Operator Interfaces** | Mount `http` routes (`http_foot`), `mcp` mount (`/mcp` JSON-RPC) | `src/foil/stdlib/runtime/http_foot.foil`, `extras/mounts/mesa_chat/mesa_chat_mount.foil` | `Listen port` in `http_foot` takes only a port; host/DO firewall must restrict HTTP/MCP ports to loopback/SSH tunnel and expose only SSH (22/tcp) + Mesa (UDP). |
| **File I/O Boundary** | `ReadFile`/`WriteFile`/`Stamp` jailed to `--file-root` | `x/eden` | Secrets (DigitalOcean API token) live in a dedicated `0600` file outside `snap/arena.dat` (or process-local `host-arguments`), never committed into namespace records. |

---

## 2. Four Strictly Separated Identities

1. **Shrine / Instance Identity (`instance_id` / `node_id`)**: Durable 128-bit Shrine sovereign ID (`0x...`) derived from the instance's first Ed25519 key (`io/mesa/ring` via `MesaName`). Survives IP changes, host reboots, and cold restore onto replacement hardware.
2. **Host Identity (`host_id`)**: Durable logical host identifier allocated by the ops Shrine at provisioning intent time (e.g., `host-<hex16>`), bound on enrolment to the host's durable Ed25519 host public key (`host_pubkey`, stored in `/var/lib/shrine/host/host.key`).
3. **Provider Resource Identity (`provider_ref`)**: Opaque provider-scoped tuple `(provider_id, external_id)` — for DigitalOcean, `("do-primary", "droplet:<numeric_id>")` plus action refs `action:<numeric_id>`. Never used as a primary key for Shrine instances or Mesa peering.
4. **Release Identity (`release_id`)**: Immutable SHA-256 content digest (`sha256:<64-hex>`), optionally aliased by a human label that resolves to one immutable digest before deployment. Mutable `latest` references are rejected.

---

## 3. Portable Headless Linux Release Artifact

### 3.1 Artifact Layout

Built once on `x86_64-linux` (CI or Linux builder via `nix build .#runtime`), published to an HTTPS artifact store (GitHub Releases by default):

```text
shrine-linux-amd64-<short-digest>.tar.zst
  bin/
    wisp                  # enki runtime binary (patchelf'd to bundled lib/ + loader)
    scry                  # enki offline snapshot root inspector
    shrine-launch         # lean headless Python 3 (stdlib-only) launcher
    shrine-mint           # headless key minter (standalone version of x/mint)
    shrine-ctl            # local operator helper (status, checkpoint, upgrade, restore)
  lib/
    ld-linux-x86-64.so.2  # bundled glibc loader + minimal .so closure
  genesis/
    template/
      arena.dat           # pre-staged compiler + stdlib + core mounts library
    src/                  # frozen src/plan, src/reaver, src/foil for --file-root
    extras/mounts/        # frozen release mounts
  systemd/
    shrine@.service       # parameterized systemd unit template
  manifest.json           # immutable release contract metadata
  manifest.sig            # detached Ed25519 signature over manifest.json bytes
  install.sh              # idempotent installer (never touches /var/lib/shrine)
```

### 3.2 Release Manifest Contract (`manifest.json`)

Records:
- `schema_version`, `release_id`, `label`, `git_commit`, `enki_rev`
- `target`: `os`, `arch`, `min_kernel`, `min_ram_mb`, `min_disk_gb`
- `compatibility`: `runtime_abi`, `persistence_format`, `sovereign_shape`, `va_window_mode`, `mesa_wire_version`, `compatible_from_persistence`
- `genesis`: `template_sha256`, `mounts`
- `files`: per-file `sha256:...` digests

### 3.3 Three-Layer On-Disk Separation

```text
/opt/shrine/
  releases/<release-digest>/   # root:root 0755, immutable
  current -> releases/<digest> # atomic symlink

/etc/shrine/
  trust-roots.json             # release pubkey, optional controller pubkey/node_id
  host.json                    # host_id, role ("ops"|"worker"), release_digest, mesa_port, http_port
  secrets/
    do-token                   # 0600 shrine:shrine — OPS HOST ONLY, operator-provisioned post-boot

/var/lib/shrine/               # shrine:shrine 0750 — NEVER touched by install.sh
  host/
    host.key                   # 0600 Ed25519 durable host identity key
    host.pub
  instances/<instance-id>/
    world.json                 # Eden world descriptor + compatibility metadata
    snap/arena.dat             # GC3 orthopersistent arena
    mesa/                      # EXTERNAL TO SNAPSHOT ROLLBACK!
      ring, ring.manifest, ring.authority, mark, address
    work/                      # ephemeral runtime file-root
    checkpoints/               # local quiesced cold checkpoints
```

---

## 4. Native Ops Namespace (`/<self>/ops/...`)

Implemented as Foil 1.0 (`~~ next`) mounts under `extras/mounts/`:
- `ops_control`: Pure state model, policy guardrails, enrolment verification, audit log, and HTTP API (`/ops/api/...`).
- `do_provider`: DigitalOcean provider foot (`/io/do` + `/out/do` outbox consumer) over native `Fetch` (op 83).
- `ops_agent`: Worker-side mount (enrolment claim over Mesa, heartbeats, compatibility probe, bounded command execution).
- `test_orch`: Multi-node test orchestration mount (`/ops/runs/...`) with built-in distributed test suites and TTL teardown guardrails.

### Namespace Paths

```text
/<self>/ops
  /config
  /providers/<provider-id>
  /releases/<release-id>
  /hosts/<host-id>/{desired, provider, enrolment, observed}
  /instances/<instance-id>
  /operations/<op-id>
  /checkpoints/<instance-id>/<ckpt-id>
  /audit/<seq>
  /runs/<run-id>/{spec, status, hosts/<slot>, cases/<case-id>}
```

### Policy Guardrails
- `active_or_pending_hosts < config.max_hosts` (default `4`)
- `size` in `config.allowed_sizes` (default `["s-1vcpu-2gb", "s-2vcpu-2gb", "s-2vcpu-4gb"]`)
- `region` in `config.allowed_regions` (default `["nyc3"]`)
- `release_id` must resolve to an existing verified `/ops/releases/<id>` record (never `latest`)
- `decommission` requires matching `host_id` + `external_id` AND provider-side ownership tag verification before `DELETE /v2/droplets/{id}`

---

## 5. DigitalOcean Provider Binding (`do_provider`)

- Registers Helm foot at `/<self>/io/do` consuming `/<self>/out/do` outbox cards via `Fetch` (op 83).
- Commit-before-effect: intent and outbox card commit via `Save` before any external HTTP call.
- On crash/restart before `foot_command/retire`, Helm re-delivers unretired outbox cards via `boot_fact`.
- **Ambiguous create reconciliation:** On timeout/network/5xx error during `POST /v2/droplets`, inspect `GET /v2/droplets?tag_name=shrine-intent:<op-id>` before retrying; if still absent, transition to `needs_attention` (`ambiguous_create`) rather than creating duplicates.
- **Rate limits:** Honor `429`, `Retry-After`, and `RateLimit-Remaining`/`RateLimit-Reset` with bounded exponential backoff + jitter.
- **Secret isolation:** Read DO Bearer token strictly from host-local `0600` file `io/do/token` (or process-local host-args); never store in namespace, `out_card`, diagnostics, or logs.

---

## 6. Cryptographic Enrolment & Authenticated Control

- Ops Shrine mints a 32-byte single-use enrolment token (`Entropy`, TTL 15 min), stores only `sha256(token)` on `/ops/hosts/<id>/enrolment`, and passes plaintext token + pinned `(controller_id, controller_pubkey, controller_ip, controller_mesa_port)` in worker `cloud-init`.
- Worker boots from pinned release, mints durable Mesa key (`ring`), writes controller card at `/<worker>/io/mesa/<ops>`, publishes signed enrolment claim at `/<worker>/our/<ops>/ops/enrol`, and knocks over Mesa UDP.
- Ops Shrine verifies source IP against pending `provider_ready` host, validates `host_id`, expiry, `sha256(token)`, `expected_release_id`, host Ed25519 signature, and Mesa-authenticated `instance_id`.
- On success: atomically burns `token_hash`, commits `enrolment=enrolled` + `op=ready`, publishes `/<ops>/our/<worker>/ops/enrolled`. Worker deletes local `enrol.json` and begins 15s heartbeats.
- On failure (expired/reused/wrong release/unauthorized): culls peer card (blocking peer in Mesa authority) and records rejection + audit entry.

---

## 7. Persistence, Compatible Upgrades & Cold Recovery

- **Upgrades:** Stage and verify new release -> validate `compatible_from_persistence` + `runtime_abi` before opening `arena.dat` -> quiesce + cold checkpoint -> atomic `/opt/shrine/current` switch -> start & verify `EDEN-RESUMED` + heartbeat.
- **Cold Checkpoints & Restore:** Quiesced shutdown checkpoints verify `arena.dat` SHA-256 and `scry snap root`. Restore replaces `snap/arena.dat` ONLY while preserving `mesa/{ring*,mark}` so `mesa_wire/resumed` detects rollback and increments `rift`.
- **Full Ops Shrine Recreation:** `x/do-bootstrap --restore <checkpoint> --identity-bundle <mesa-bundle>` recreates the ops Shrine on fresh hardware without needing the original running controller.

---

## 8. Two-Tier Testing Strategy

- **Tier 1 (CI / Loopback, \$0):** Real `Fetch` op 83 against a local mock DigitalOcean API server (`http://127.0.0.1:<port>/v2`) with deterministic fault injection (HTTP 202 polling, 429 + `Retry-After`, 500, timeout + ambiguous create, pagination, foreign resource refusal, controller crash mid-create, expired/reused enrolment rejection, incompatible release rejection, cold restore).
- **Tier 2 (Live DigitalOcean, operator-authorized & budget-capped):** Real Ubuntu 24.04 LTS Droplets running `testnet-acceptance-v1` and `mesa-two-node-v1`, exercising clean install, native provisioning, Mesa mesh, process restart, Droplet reboot, compatible upgrade, cold restore, and scoped teardown.
