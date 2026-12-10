# Groundwire (`%urbtc`) Verifier Mount

Companion identity verifier mount for Shrine's domain-agnostic Mesa foot (`mesa_wire`).

## Usage

Start a Shrine world with both `mesa` and `groundwire` mounts:

```sh
x/eden --node "$node" --ring ring --mount mesa --mount groundwire ...
```

Configure Bitcoin P2P access on `/<self>/io/groundwire`:

- `/network`: `"mainnet"` (default), `"testnet3"`, `"signet"`, or `"regtest"`
- `/btc_host`: Bitcoin P2P peer host (default `"127.0.0.1"`)
- `/btc_port`: Bitcoin P2P peer port (default network port)
- `/domain`: domain tag (default `"urbtc"`)

## Namespace Interface

- Sets `/domain`, `/managed = 1`, and dynamic `/ready` (`0`/`1`) on `/<self>/io/mesa`.
- Reads stranger knocks from `/<self>/io/mesa/<peer>/knock` (including `/pass`), verifies them via `gw_provider` over `btc_foot`, and writes verified peer cards (`/<self>/io/mesa/<peer>`) or non-admitting rejection/unavailable records on `/<self>/io/mesa/<peer>/stand`.
- Propagates live BIP-158 tip-spend and reorg withdrawals by poking `/withdrawn = 1` onto `/<self>/io/mesa/<peer>`, and refreshes own pass evidence via `/pass` on `/<self>/io/mesa`.
- Supports manual outbound verification requests at `/<self>/io/groundwire/verify/<peer>`, known-public sponsors at `/<self>/io/groundwire/known/<peer>`, and own-identity custody entries at `/<self>/io/groundwire/own_entry`.
