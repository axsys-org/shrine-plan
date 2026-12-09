# mesa_chat

End-to-end encrypted, peer-to-peer chat between Shrine worlds over Mesa UDP.

- Served at `/mesa-chat` by Shrine's native `http_foot`.
- Automatically pulls in the `mesa` foot (`dependencies: ["mesa"]`).
- Works both with direct Mesa Ed25519 identities (`x/mint`) and alongside the `groundwire` (`%urbtc`) Bitcoin Taproot verifier mount.

## Quick Start (With a Friend)

Each person runs one command on their own machine (use your LAN or public IP in `--address` and forward that UDP port if across the internet):

```sh
# You:
./x/mesa-chat --dir ~/.shrine-chat --port 8130 --address YOUR_IP:39461

# Your friend:
./x/mesa-chat --dir ~/.shrine-chat --port 8130 --address FRIEND_IP:39461
```

Then open `http://127.0.0.1:8130/mesa-chat` in your browser:

1. Click **My Invite** → **Copy Invite JSON** and send it to your friend.
2. Your friend clicks **+ Add Friend**, pastes your Invite JSON, and sends you a message.
3. Because your Shrine has never seen them before, Mesa runs its first-contact proof protocol and shows them under **Incoming Knocks**.
4. Click **Accept** — your encrypted 1:1 channel opens and their message + public profile arrive immediately over Mesa UDP.

### Local Two-World Test on One Machine

```sh
# Terminal 1 (Alice):
./x/mesa-chat --dir /tmp/chat-alice --port 8130 --address 127.0.0.1:39461

# Terminal 2 (Bob):
./x/mesa-chat --dir /tmp/chat-bob --port 8131 --address 127.0.0.1:39462
```

Open `http://127.0.0.1:8130/mesa-chat` and `http://127.0.0.1:8131/mesa-chat` side by side.

### With Groundwire (`%urbtc`) Bitcoin Verification

Pass `--groundwire` to `./x/mesa-chat` (or `--mount groundwire --mount mesa_chat` to `x/eden`). In **+ Add Friend**, switch to the **Groundwire (%urbtc) Verify** tab and paste your friend's PeerId + Kelvin-8 pass hex.

## Namespace Layout

All replicated records contain pure data pails only (no code/laws):

- Private 1:1 messages (encrypted pairwise by Mesa):
  - `/<self>/our/<peer>/chat/m/<id>` → `/body`, `/ts`, `/seq`, optional `/reply`
- Signed public profile (replicated to all admitted peers):
  - `/<self>/our/public/chat/profile` → `/name`, `/bio`, `/updated`
- Local private metadata (never replicated):
  - `/<self>/app/mesa_chat/peers/<peer>` → `/alias`, `/last_read`

## Verification

```sh
# Foil style lint:
./x/foil-lint --warnings-as-errors extras/mounts/mesa_chat/*.foil

# Mount contract + native unit test suite:
python3 extras/x/check --mount mesa_chat

# Live two-Shrine-over-Mesa E2E test:
python3 extras/mounts/mesa_chat/check.py
```
