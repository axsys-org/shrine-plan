# Precinct

Precinct draws an agent harness as a strategy-game base. Projects are buildings,
agents are hands that fly between them, tasks form a tech tree called the weft,
and everything private sits in an undercroft beneath the map. Every object is a
record in a Shrine world; the page reads and writes that world through MCP.

## Start

Run from this directory, each command in its own terminal:

```sh
./start_world.sh      # a loopback-only world on 127.0.0.1:8150
python3 seed.py       # write data/base.json into the world
python3 server.py     # the page on http://127.0.0.1:8151
```

The launcher needs macOS, Nix and `clang`. Stock Wisp binds every interface;
`loopback_bind.c` confines this world's port to 127.0.0.1. The endpoint has no
credential, so any local process can read and write the world. With the world
down, the page draws `data/base.json` and marks the link `SNAPSHOT`.

A checkout whose `x/eden` has `--world` keeps the world in `run/world` and
resumes it. This branch predates that flag: each start is a fresh world, and
`seed.py` rebuilds it. Replaying the seed replaces the seeded records.

Three.js 0.160 loads from jsDelivr through `/vendor/three/`. Unpack the package
into `web/vendor/three` to run offline. Add `?q=low` for a lighter render.

## The namespace

| Path | Holds |
| --- | --- |
| `/user/harness` | owner, node, and the rule that divides the layers |
| `/user/harness/open/{projects,tasks,skills,memories,outposts}` | the surface: what teammates may see |
| `/user/harness/sealed/{projects,tasks,skills,memories}` | the undercroft: what stays on this node |
| `/user/harness/sectors` | named districts and their map positions |
| `/user/harness/views` | six native cells: tasks by status and by project, hands by status, counts |
| `/agent/<hand>` | one record per hand: model, family, status, station, task |

A project carries `form` (its building), `plot` (map position) and `sector`. A
task carries `project`, `status` (`done`, `active`, `open`, `idea`), `when`,
`by`, and `after`: the tasks it waits on. Each prerequisite is also a
`needs/<task>` reference, so the index can walk the weft. A task with an
unfinished prerequisite shows as locked.

## The map

- **Surface.** Fourteen buildings around the Sanctum, grouped as Loom Quarter,
  Foundry Row, the Docks and Signal Hill. A label shows each building's tasks as
  a bar: done, in progress, available, locked, idea. Shards beside a building
  are its memories; the steles by the Sanctum are skills.
- **Undercroft.** Press `U`. The deck turns to wire and the sealed layer shows:
  the vault under the Sanctum, the fleet ledger under Comet Fleet Ops, the local
  machine, the side project. Violet rings on the surface mark what lies below.
- **Hands.** A dormant hand docks at its station. A working hand orbits the
  building of its task and threads a beam into it. A hand that writes to the
  world flies to the building its write touched.
- **Outposts.** The sibling repositories sit on islets off the shelf, with the
  commit each was synced to. Two dashed plots mark where teammates' nodes land.
- **Weft.** Press `T`: every task, laid out by dependency depth, one lane per
  project.
- **Replay.** Press `R`: the dated history runs as a time-lapse, each building
  founded at its first task.

## Orders

Each order is one write, tagged `who: commander`, and appears in history.

| Key | Order | Write |
| --- | --- | --- |
| `N` | New task at the selected building | a task record, `status: open` |
| `G` `C` `O` | Start, complete, reopen the selected task | a poke of `status` and `when` |
| `I` | Assign the task to a hand | pokes the task's `by` and the hand's `task`, `status` |
| right-click a building | Station the selected hands there | pokes each hand's `station` |
| `V` | Stand the selected hands down | pokes `status: dormant` |

Right-clicking open ground moves the selected hands there; that order stays in
the page. `WASD` pans, the wheel zooms, `Q` and `E` turn, a drag box-selects
hands, a double-click flies to a building.

The page polls `history after <epoch>` every 2.5 seconds, so a write from any
MCP client shows up as a comms line, a pulse on the building, and a visit from
the hand whose name matches the event's `who`.

## Boundaries

An order changes a record; it does not start a model. A hand acts on an order
only if a process watches `/agent/<hand>` and runs the task it finds there. The
split between open and sealed is a path convention; nothing yet stops a sealed
record from leaving the node. The seed was written from session titles, memory
notes and branch logs on 2026-11-16: each task's `source` slot names where it
came from, and sealed records hold no hosts, keys or codes. The traffic on the
conduits is decoration, paced by how much work waits at each building.
