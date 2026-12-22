# Shrine extras

For **Mondo** development, use the [Petafab guide](mounts/petafab-engine/DEVELOPING.md) to choose a mount, run a [Goo component](mounts/petafab-goo/README.md) or author a [material and render passes](mounts/render/README.md#liquid-glass-studio).

The [geometry mount](mounts/geometry/README.md) lets Foil programs pin, inspect and edit contours and triangle meshes independently of a renderer.

For a worked example, read [Making a Grove and Goo mount](tutorials/grove-goo-mount.md).
Its runnable `hello-grove` mount includes a notes list, reader, and editor.
For a bilingual study application with persistent Goo actions, see
[Beit Midrash](mounts/torah-study/README.md): a cited sugya, a kushya, reusable
distinctions, and forked readings.

Explore the shared component styles in the [Goo style zoo](mounts/goo-style-zoo/README.md).

For the foundations and refactor choices, read [Goo and Shrine from records to
interfaces](design/goo-shrine-elements-and-topoi.md): current view/pane contracts,
native elements, selection, topoi, and proposed boundaries for new capabilities.

Optional applications shipped in the core repository. Each directory under
`extras/mounts/` is a flat source bag. From the repository root, `x/eden` reads
these live sources by default:

```sh
x/eden --mount explorer
x/eden --mount debugger --mount srs --mount codex --check
x/eden --extras-root /path/to/other/extras --mount explorer
```

`web` owns shared browser routes, page composition and stylesheet.
`openrouter` supplies the generated client used by Chat; regenerate it with
`extras/x/generate-openrouter`. `explorer` adds `/ns`.
`debugger` depends on `web` and `codecs`, publishes `/gov/debug`, installs
`/app/debug`, and owns `/debug` and `/debug-read`. `srs` publishes `/gov/srs` as
an installable template and automatically installs `/app/srs`. Additional SRS
instances can still be installed from that template. `codex` registers its driver
and owns the bridge's lifetime; set `CODEX_BIN` for a real server (`--check` uses
the fake server).
Chat, demo, Life, Loom, Nenex and Watch publish their modules and activate their
manifests. Hyp retains its standalone runner. Board and tic-tac-toe retain their
legacy declarative source bags; they had no Eden startup entrypoint.

## Descriptor version 1

`mount.json` declares:

- `name`, `version`, `dependencies`: identity and ordered prerequisite names.
- `modules`: logical Foil name to flat filename. File relocation does not rename
  definitions; `apps/life/main` remains `apps/life/main`.
- `grove`: ordered units with `root` segments, ordered `files`, and optional
  compiler `prelude` module.
- `roots`: complete publication ownership, matching modules and Grove units.
- `assets`: HTTP asset name to required flat filename.
- Hook entrypoints are explicit `{module, entry}` references to this mount or a
  declared dependency's module.
- `publish`: mount home, manifest text, and candidate namespace to
  `either[str namespace]`. Runs after Foil/Grove compilation on every publication,
  including initial scans and core reload. Failure discards the entire candidate.
- `activate`: namespace to `either[pail namespace]`; fresh boot only, after all
  initial publications succeed. This is where applications seed their data.
- `install`: mount home and namespace to `either[pail namespace]`; runs after
  activation on fresh boot and inside each core-reload candidate. Refreshes runtime
  bindings without resetting application data. Saved-world resume retains them.
- `http`: `{module, entry}`; captured `[filename, bytes]` rows and namespace to
  `http_foot/config`. `routes` declares claims; duplicate claims are rejected.
- `start`: `{module, entry}`; helm handle and host argument strings to
  registration result. Runs on fresh boot and saved-world resume, with fresh
  host arguments; it registers actors without reinstalling application records.
- `host`: Python file with optional `validate(manifest)` for application-specific
  descriptor checks during selection, and `prepare(root, work, check, cleanup, context)`
  returning the folder the world reads and string arguments, `scan(root, folder)`
  for a build step before each wire reload, `ready(url, context)` once the world
  serves, and `check(url, node, timeout)` for integration checks. A hook that builds files writes them into the mount's
  folder: the runtime reads that folder where it is. `context['io']` is the
  world's own folder, which the runtime sees as `/io`. Register companion
  cleanup on the supplied `ExitStack`.
- `cache_initial`: opt in to reusing the initial namespace on disposable HTTP
  launches. Only use this for deterministic publication, activation and
  installation. Keep credentials and external effects in service startup.
  Every dependency must opt in. The cache key covers the staged modules,
  kernel, flat source folders, mount order, node, port and compiler tier.
  Each launch resumes a private copy through Eden's normal host handshake.
  Set `EDEN_INITIAL_CACHE=0` to force fresh publication. Saved worlds,
  terminals, editor wire sessions and explicit Mesa identities bypass this cache.
- `tests` and `files`: test module mappings and original-path migration inventory.
  These are not overlaid into core at runtime.

Before activation and installation, Eden publishes `compiler_services/capabilities`
at `/<node>/compiler/services`: artifact-slot locations, read-only definition
inspection, and expression evaluation against an explicit artifact (or the default
compiled runtime context). These operations return metadata or values; they do not
write the namespace. Explorer's `compiler_bindings` install hook adapts them to
Goo documentation and value editing, and installs Explorer’s local command grants.
Core reload refreshes the services and
adapters in the candidate; saved-world resume retains the saved bindings.

Declarative workspaces belong to Explorer. Workspace mounts explicitly select
`goo_workspace_mount/publish`, `goo_workspace_mount/install`, and
`goo_workspace_mount/routes` as their hooks and list their page/asset URLs in
`routes`. A mount with manual routes can compose `goo_workspace_mount/routes`
inside its own HTTP hook. Its host `validate` hook uses Explorer's
`workspace_manifest.py` schema checks. Eden has no workspace flag or implicit
workspace registration, installation, or route expansion.

The filesystem adapter stages files under `/<node>/io/fs/<name>`.
The compiler reads the accepted tape at `/<node>/tap/<name>` at one
y case with versioned dependency paths. Definitions remain under
`/lib` and `/gov`. Installed instances remain separate. Rescans
publish valid candidate outputs atomically and retain the last successful output
on failure. Activation runs only on fresh boot. Existing instances and direct
HTTP handler closures remain pinned until explicitly installed or reloaded.
Published assets update through the source publication path. No watcher or
automatic migration runs.

Fresh boot registers all source mounts, installs the compiler hand, and submits
initial scans through the same admission and publication path used by the
filesystem foot. Each mount must publish successfully before application
installation and service startup.

With `x/eden --world DIR`, Eden checkpoints the prepared namespace before
starting services. The world's phase at `/<node>/io/eden` advances from
`saved` to `ready` on success. If a service fails to start, the phase
becomes `failed` and the next launch retries from the checkpoint. See
[Starting a world](../MOUNTS.md#starting-a-world) for the host handshake.

Resume launches that saved code and namespace and opens the launcher's mounts
in it: a mount the world does not hold is added, and a changed `mount.json`
is taken. It then assembles the HTTP routes and the `start` hooks from the
published mount images and restarts the filesystem and HTTP feet. Eden checks
granted folders against their saved contents. Settled, identical folders cause
no scan events. Changes and failed checks go through Helm to the same compiler
hand used during a running session. Invalid changes record a failure while
saved services continue to run.

Host companions are recreated by `host.prepare` on every launch. Their current
ports, tokens, and other string arguments are passed to the service entrypoints;
these arguments are excluded from the saved startup and compiler closures.
Service readiness does not imply that asynchronous source updates have finished:
inspect `/sys/fs/source/epoch` and `/sys/fs/source/ready` on the mount record when
publication readiness matters.

The debugger's host entrypoint builds through `extras/flake.nix`, whose Mash
input is pinned separately from core's tools. Source rescans refresh current
checkout contents; changed browser inputs rebuild their captured assets. Core's
bare shell does not need Node, pnpm or Mash, and bare Eden does not read these
application sources. There is no external extras repository input or pin.

## Validation

From the repository root, enter core's Nix shell (or set `WISP`) for Foil checks:

```sh
extras/x/check
extras/x/check --contracts-only
extras/x/check --mount life --mount codex
extras/x/check-goo
extras/x/check-rescan
extras/x/hyp --check
python3 extras/mounts/codex/codex_bridge_tests.py
nix develop path:./extras#debugger --command python3 extras/mounts/debugger/check-debugger.py
```

`extras/x/check-goo` is the production compatibility suite, also run by CI.
It builds the locked Mash Nix artifact and validates native contracts, prepared
geometry, and a disposable real Eden instance in Chromium. The application gate
uses production asset hooks and a test-only panes fixture. `goo-inspector` is the
only deployed Goo view consumer; SRS and Grove-dev retain domain/development
behavior without Goo views. See the
[application integration guide](mounts/explorer/APPLICATION-INTEGRATION.md).

Debugger and SRS declaration tests and debugger transport fixtures call
`eden:prepare` with each mount's name and descriptor. Seeds, source scans, compiler hands,
publication, and activation follow the production path; synthetic paging data
is supplied only after preparation. Fixtures capture the real host-built assets
and route registrations too.
`python3 x/test_runner.py debugger-boot` boots the unmodified debugger mounts,
builds their assets, and checks pages, journal reads, physical reads, and assets
over HTTP. This smoke test is part of the normal core test inventory.

The remaining extras unit tests assemble a disposable fixture tree from core
and the flat descriptors. That compatibility layout exists only inside the
unit-test worker. Runners default to core in the parent of `extras/`;
`--core-root` or `SHRINE_CORE_ROOT` can select another core checkout.
`migration.json` records the original core paths and their destinations relative
to this directory.
