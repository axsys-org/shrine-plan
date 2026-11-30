# mesa

Registers the foot at `/<self>/io/mesa`: the one place a world meets other worlds.

- `src/foil/net.foil`: the rules of publication and landing, pure.
- `src/foil/mesa_foot.foil`: the foot's rules, as steps over its state and the world's.
- `src/foil/mesa_wire.foil`: the actor that gives the foot its socket and tells Mesa the cards.
- `src/reaver/mesa.rvr`: the only file that names a call of the Mesa bridge in the runtime.

## Names come from keys

**A world's name comes from its first key.** The key is made before the world (`x/mint`), and the world starts
under the 128-bit name that key gives. The name stays when the world changes its key.

- a world whose name its key does not give does not start a foot
- a card at life 1 is checked the same way: its key must give the peer's name, or the card is refused
  (`NotItsName`) before Mesa sees it

So at life 1 nobody can put a wrong key on a card.

## After the first key, identity is a trusted setup

**Whoever writes a later key on a peer's card decides that it is the peer's.** A person, a script or a hand
writes each card. The foot hands the card to Mesa and Mesa accepts it. There is no verifier, so:

- when a peer changes its key, someone has to write the new key on its card, and nothing from that peer lands
  until they do
- a wrong key written at a later life is accepted, and the right key then needs a life after that

This is not Groundwire identity. The card stands in for a verifier. When a verifier exists it takes the place of
whoever writes the cards, and no rule here changes.

What Mesa does with the keys: it signs every public page with the world's key, and checks every public page
from a peer against the key it accepted for that peer (`mesa-jael`). A page for one peer is checked with a
secret the two worlds share, which Mesa makes from their keys. The rules of this mount sign nothing and check
no signature.

## First contact

A world with no card here can knock. When it hints this world, the hint comes from an address that no card
names. The foot's socket keeps the packet from the engine and asks that address for a proof: the stranger's
pass, signed by the stranger's key. Mesa checks that the pass gives the stranger's name and that its key
signed the proof. A stranger that passes is recorded where its card would be, as `knock`:

- `/<self>/io/mesa/<stranger>/knock`: its `key`, the `life` of that key, and the `host` and `port` it spoke from

A knock makes nobody a peer and lets nothing in. Someone accepts the stranger by writing its card from what
the knock says. Nothing of a stranger reaches the world before that.

Anyone can make a key and knock, so a world keeps at most 64 knocks. When it holds that many, a new stranger is
not recorded until someone removes a knock or accepts one and removes it.

Two limits:

- the world that speaks first needs the other world's card, with its key. Only the world that is spoken to
  learns the key from the proof
- the proof holds for the first key. After a stranger changed its key, its proof shows a key that the name
  alone does not give, and whoever accepts it trusts that key

## What it does

A world publishes what it writes beneath `/<self>/our/<peer>` to that peer, and what it writes beneath
`/<self>/our/public` to every peer it knows. What goes to one peer is for that peer alone: Mesa seals the name
of each page, encrypts the page, and serves it to that peer only. What is public is sent as it is.

A root is a record: `/<self>/our/public`, or `/<self>/our/<peer>`. A world makes the public root, and the root
for each peer it has a card for, when it starts. A root must be there before anything is written below it. Write
the root first, or in the same write as what is below it. A reader refuses a root that was made after its names.

A reader holds a publisher's names under the same names, in a store it keeps for that publisher beside its own
(`namespace.peers`): what `A` writes at `/A/our/B/doc`, `B` reads at `/A/our/B/doc`. That store is not part of
the reader's own names, and the reader runs no behaviour and judges no contract in it. What the reader knows
about it is in the reader's own records below the card:

- where each root stands: `/<self>/io/mesa/<publisher>/stand`
- the version and content hash the publisher gave each name: `.../said/...`

A peer is a card with a `key`, a `host` and a `port`, plus a `life` and a `rift` when they are not 1 and 0. The
card is a request to Mesa. Mesa refuses a lower life, and a different key at the same life. A peer whose card
was removed stays blocked until a card with a higher life is written. When Mesa refuses a card, the foot writes
the key and the reason beside the card (`barred` and `cause` on `stand`), and that peer is not a peer of the
foot. The foot reads cards and never writes them.

Packets are UDP datagrams on the Mesa-v1 wire, on one socket, on the `port` of the foot's record. A packet from
an address that no card names is dropped.

## Files beside the world

Mesa keeps four files for a world in `io/mesa/`. They are in the world's folder but not in the world's store.
The foot's record, `/<self>/io/mesa`, can name another place for `ring` and `mark`.

- `ring`: the private key. Only the runtime reads it. Each later key gets a file of its own (`ring.2`).
- `ring.manifest`: which key Mesa signs with.
- `ring.authority`: what Mesa accepted for each peer, and each block.
- `mark`: the rift, the highest epoch announced, and the lowest key manifest the world accepts.

A new world starts with the key file `x/mint` made for it. A world that has stated a key is never given
another, and stays silent without its key file. A world changes its key when someone writes a later `life` on
its record. Its peers follow when someone writes the new key and that life on their cards.

If one of the four files is damaged or unreadable, or a world that has run before has no mark, the foot does
not start. It says why and overwrites nothing.

## What this mount does not do

- **No proof of a past publication for a third party.** A reader keeps the version and the content hash a
  publisher gave for each name. It keeps no signature: Mesa checks each page and hands the rules only the
  bytes. A page for one peer has no signature at all. Mesa checks it with the secret the two worlds share, so
  either of them could have made it. The smallest fix is in libmesa: a finished read of a public page that also
  gives its signature. Shrine makes no signatures of its own in their place.
- **No verifier.** See the second section. First contact covers the first key only.
- **The private key is on the machine.** It is a file only the runtime reads, and it is in the runtime's
  memory. Someone who takes over the host can take it. There is no signer outside the process.
- **The key files travel with the folder.** Restoring only the store (the folder `snap`) leaves them alone, so
  an old key of the world or of a peer does not come back. Restoring the whole folder from a copy rolls them
  back too, and nothing in that folder can prevent it.
- **A full engine is replaced.** An engine holds 64 MiB of bound pages. When it is full the foot makes a new
  engine on the same socket. Reads in progress stop and a later hint starts them again. A name always has the
  same content, so the new engine gives the same page for it. Mesa can retire old names in order
  (`RETIRE_BEFORE`), but a sealed name is random bytes and has no order, so the pages for one peer cannot be
  retired that way.
