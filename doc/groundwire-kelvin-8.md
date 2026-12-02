# Groundwire Kelvin 8 Binary Specification

Protocol version **kelvin 8** replaces kelvin 9's Hoon `jam`/`cue`/`mat` noun serialization with canonical binary framing using Bitcoin's CompactSize (`csize`) integer encoding only for variable-length fields.

This specification covers Shrine-to-Shrine attestation packets, on-chain Taproot state commitments, and optional `OP_RETURN` publications.

---

## 1. Primitives & Byte Order

| Primitive | Width | Encoding |
|---|---|---|
| `u8` | 1 B | Unsigned 8-bit integer |
| `u16_le` | 2 B | Little-endian unsigned 16-bit integer |
| `u32_le` | 4 B | Little-endian unsigned 32-bit integer |
| `u64_le` | 8 B | Little-endian unsigned 64-bit integer |
| `peer_id` | 16 B | Little-endian 128-bit peer identifier |
| `hash32` | 32 B | Raw Bitcoin wire byte order (txid / block hash, no display reversal) |
| `ed25519_pub` | 32 B | Raw Ed25519 public key bytes |
| `secp_pub33` | 33 B | Compressed secp256k1 public key (`0x02` or `0x03` followed by 32-byte big-endian X coordinate) |
| `domain` | 5 B | Fixed 5 ASCII alphanumeric bytes (`[0-9A-Za-z]{5}`); Groundwire Bitcoin is `"urbtc"` (`75 72 62 74 63`) |
| `csize` | 1, 3, 5, or 9 B | Canonical Bitcoin CompactSize unsigned integer |

### Canonical CompactSize (`csize`)

| Value range | Encoding |
|---|---|
| `0 ..= 0xfc` (0..252) | `u8(n)` |
| `0xfd ..= 0xffff` (253..65535) | `0xfd \|\| u16_le(n)` |
| `0x10000 ..= 0xffffffff` | `0xfe \|\| u32_le(n)` |
| `0x100000000 ..= 0xffffffffffffffff` | `0xff \|\| u64_le(n)` |

Decoders **MUST** reject non-canonical (overlong) `csize` encodings and any trailing bytes after the end of a top-level structure.

**Usage rule**: `csize` is used **only** for genuinely variable-length byte slices, lists, and labels (`dat`, `xtr`, `custody_log` entry count, and DNS turf lists/labels). Fixed-width integers, keys, hashes, satpoints, domain tags, and option tags are encoded directly without `csize`.

---

## 2. Satpoint (`sont`)

Fixed **44 bytes**:

```text
sont := txid:hash32 || vout:u32_le || offset:u64_le
```

`txid` is the 32-byte wire-order transaction ID creating the output; `vout` is the 0-based output index; `offset` is the 0-based satoshi offset within that output (`offset < output.value`).

---

## 3. Immutable Tweak Data (`dat`) & Suite-C Pass

In kelvin 8, the **kelvin version leaves `dat`** so future protocol kelvin bumps do not alter an identity's key tweak or derived peer ID. For domain `"urbtc"`, `dat` is a fixed **49 bytes**:

```text
dat := domain[5] ("urbtc") || spawn_sont[44]
```

The self-delimiting Suite-C pass envelope is:

```text
pass := 0x63 ('c')
     || genesis_pub:ed25519_pub          (32 B, immutable untweaked genesis key)
     || live_pub:ed25519_pub             (32 B, current messaging/signing key)
     || csize(len(dat)) || dat           (variable across domains; 49 B for "urbtc")
     || csize(len(xtr)) || xtr           (mutable attestation payload; excluded from key tweak)
```

- `genesis_pub` and `dat` fix the peer identity; `xtr` is excluded from the key tweak and grows as custody moves occur without changing the peer's name.
- `live_pub` MUST equal `snapshot.live_key` of the latest verified on-chain opening.
- The 128-bit Suite-C `PeerId` is derived identically in `libmesa` (`BoundPass::new`) and Shrine (`gw_pass/derive_peer_id` via `Ed25519AddScalarPub`):
  - `scalar := SHA256(atom_bytes(genesis_pub[32] || atom_bytes(dat)))` (stripping trailing `0x00` bytes).
  - `name_key := Ed25519AddScalarPub(genesis_pub, scalar)` (clear bit 255 of `scalar`, reduce mod `L`, compute `genesis_pub + (n mod L) * B`).
  - `salted := SHA256(atom_bytes(name_key))` with bytes `0..4` XORed with `"cfig"` (`63 66 69 67`).
  - `h := SHA256(salted)` (32 B); `peer_id[i] := h[i] ^ h[i + 16]` for `i in 0..16` (16 B LE / `u128`).

---

## 4. Attestation Packet (`xtr`)

The kelvin version lives **exclusively as the 1-byte head tag of `xtr`** (and of an optional `OP_RETURN` publication envelope):

- `len(xtr) == 0`: **Public onboarding packet** (no confidential custody log; ignore without rejecting/snubbing).
- `len(xtr) >= 1`: First byte is `kelvin:u8`:
  - `kelvin != 8`: **Foreign kelvin** (cannot verify; ignore/unavailable — **MUST NOT** reject/snub across kelvin upgrades).
  - `kelvin == 8`: Followed immediately by `custody_log` with no trailing bytes:

```text
xtr := 0x08 (kelvin) || custody_log

custody_log := count:csize || entry[0] || ... || entry[count - 1]
```

Bounds: `1 <= count <= 1024`. (`count == 0` is fraudulent `%empty-log`; `count > 1024` is fraudulent `%log-too-long`.)

### Custody Entry

```text
custody_entry := txid:hash32            (32 B wire-order txid spending previous satpoint via input 0)
              || height:u32_le          (4 B block height fetch hint; non-decreasing along log)
              || has_opening:u8         (0x00 = plain custody move, 0x01 = state opening follows)
              || [opening if has_opening == 0x01]
```

### Opening & Spawn Opening

```text
opening := internal_key:secp_pub33      (33 B compressed secp256k1 Taproot internal key)
        || snapshot
        || has_spawn:u8                 (0x00 = none, 0x01 = spawn_opening follows; valid ONLY on entry 0)
        || [spawn_opening if has_spawn == 0x01]

spawn_opening := spawn:sont             (44 B; MUST equal spawn_sont in dat)
              || start_height:u32_le    (4 B block height hint of tx that created spawn)
```

Entry 0 **MUST** have `has_opening == 1` and `has_spawn == 1`. Entries `idx > 0` **MUST** have `has_spawn == 0` (when an opening is present).

---

## 5. Snapshot & Fief

```text
snapshot := life:u32_le                 (4 B; MUST be >= 1; non-decreasing across openings)
         || rift:u32_le                 (4 B; non-decreasing across openings)
         || live_key:ed25519_pub        (32 B; MUST match pass.live_pub at latest opening)
         || sponsor_opt
         || fief

sponsor_opt := 0x00                     (none / self-sponsored)
             | 0x01 || sponsor:peer_id  (16 B LE)

fief := 0x00                            (none)
      | 0x01 || ipv4[4]  || port:u16_le (IPv4)
      | 0x02 || ipv6[16] || port:u16_le (IPv6)
      | 0x03 || turf_count:csize || turf[0] .. turf[turf_count-1] || port:u16_le

turf := label_count:csize || label[0] .. label[label_count-1]
label := len:csize || ascii_bytes[len]
```

Fief DNS bounds: `1 <= turf_count <= 8`, `1 <= label_count <= 16`, `1 <= len(label) <= 63`. Any unknown option/enum tag is rejected as malformed.

---

## 6. On-Chain Taproot State Commitment

For every custody entry carrying an `opening`, the verifier recomputes the Taproot output key directly from canonical Kelvin 8 bytes and compares it against the 32-byte x-only key of the sat-carrying P2TR output (`OP_1 PUSH32 <Q>`):

```text
c          := tagged_hash("gw/state-commit", encode_snapshot(snapshot))        (32 B)
leaf_script:= 0x6a 0x02 0x67 0x77 0x20 || c                                    (37 B: OP_RETURN PUSH2 "gw" PUSH32 c)
leaf_hash  := tagged_hash("TapLeaf", 0xc0 || 0x25 || leaf_script)              (32 B)
tweak      := tagged_hash("TapTweak", xonly(internal_key) || leaf_hash)        (32 B)
Q          := lift_x(xonly(internal_key)) + tweak * G                          (32 B x-only)
```

Because `leaf_script` starts with `OP_RETURN`, the script path is provably unspendable; every spend after hop 0 MUST be a Taproot key-path spend (single 64- or 65-byte witness item against a P2TR prevout).

---

## 7. Optional `OP_RETURN` Publication

For deliberate public revelation on-chain (optional, off by default):

```text
scriptPubKey := 0x6a 0x02 0x67 0x77     (OP_RETURN PUSH2 "gw")
             || 0x01 0x08               (PUSH1 kelvin=8)
             || minimal_push(payload)

payload      := encode_pass(pass) || encode_opening(opening)
```

Bounds: `len(payload) <= 1024` bytes (matching the single-fragment Mesa attestation packet budget). `minimal_push` uses direct push (`0..=75`), `OP_PUSHDATA1` (`0x4c`, `76..=255`), or `OP_PUSHDATA2` (`0x4d` + `u16_le`, `256..=1024`).

---

## 8. Verdict Classification

Every verification outcome maps cleanly onto Mesa's provider contract:

| Class | Meaning | Provider Action |
|---|---|---|
| **Valid** | All chain, Taproot, key-path, liveness, and anchor checks pass | `Accept` |
| **Fraud** | Malformed/empty/over-cap log, spawn mismatch, broken continuity, missing key-path witness, Taproot commitment mismatch, `life`/`rift` regression within log, identity key mismatch, or conflicting log fork against tracked anchor | `Reject` |
| **Stale** | Proven spent tip (`tip-unspent`), log behind tracked anchor (`tracked-lag`, `tracked-tip`, `life-monotonic`), or live reorg/spend invalidating a previously accepted point | `Withdraw` (never `Reject` / snub) |
| **Unknown / Unavailable** | Unsynced light client, tip below evidence height, fetch error/timeout, incomplete/degenerate liveness scan (`tip-scanned`), named sponsor absent from local public window (`sponsor-known`), onboarding packet, or foreign kelvin | `Unavailable` (no `Reject`, no `Withdraw`) |

Precedence on multiple failing checks: **Fraud > Unknown > Stale**.
