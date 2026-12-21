# Shrine iOS — CLIM Metal & Native UIKit Presentations

This directory builds the standalone iOS apps (`ShrineCLIM`, `ShrineChat`, `ShrineDocs`) from a single shared `SHRNPK01` bundle (`ios/build/clim-ios.bundle`) and matching AOT archive (`libclim_aot.a`).

## Backends & Launch Arguments

Both backends share one bundle root (`clim/ios_entry`) and one AOT root-hash pairing check (`clim_aot_bundle_root[32]`):

- **Default (Legacy Metal CLIM)**: Dispatches the 6-argument `clim_ios/run_shuin_chat` entry into `ShrineMetalView`.
- **Native UIKit Presentations (opt-in)**: Launch with `-ShrineBackend widgets` (and optional `-ShrineFixture chat` or `-ShrineFixture notes`). Dispatches `root(0) -> [next hello]` (frozen presentation ABI v2) directly into `ShrineWidgetsViewController` before creating any `ShrineMetalView` or Metal pipeline.
  - `chat` (`fixture = 0`): Connects the real bundled `shuin-chat` world starting at `[self 'app 'shuin_chat 'limited_hangout]` across all 8 channel scenes, resolving exact published `/sys/slot/shuin_native_composer` and `/sys/slot/shuin_entry` views with bounded 3-page physical paging (`clim_world/read_page`, 40 physical entries/page).
  - `notes` (`fixture = 1`): Mounts the real Notes `@pane` workspace (`adaptive(600)` compact navigation vs wide split) through the same generic UIKit host.

There is zero app-specific logic in `ios/src/widgets/` — changing presentation layout or views in Foil requires only rebuilding `clim-ios.bundle` and matching AOT libraries.

## Prerequisites & Environment Variables

All build scripts and project generators parameterize sibling checkouts and signing cleanly:

- `ENKI_DIR`: path to matching Enki checkout (defaults to `../enki-three`)
- `NOGFX_DIR`: path to matching `no-gfx` checkout (defaults to `../no-gfx`)
- `WISP`: path to PGO host `wisp` binary for fast Foil compilation / bundle export
- `DEVELOPMENT_TEAM`: optional Apple Developer Team ID preserved by `gen_xcodeproj.py` and `gen_app_projects.py`

When invoking `xcodebuild` from a Nix dev shell, clear Nix compiler overrides:

```sh
env -u CC -u CXX -u LD -u CFLAGS -u CXXFLAGS -u LDFLAGS \
  DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer xcodebuild ...
```

## Build & Verification Checklist

```sh
# 1. Foil layer boundary check & full CLIM regression suite (8 suites)
python3 x/foil_layers.py
WISP=/path/to/wisp SDL_VIDEODRIVER=dummy python3 x/test_runner.py \
  foil:tests/clim_widgets foil:tests/clim_desktop \
  foil:tests/clim_core foil:tests/clim_ui foil:tests/clim_protocol \
  foil:tests/clim_magic foil:tests/clim_ffi foil:tests/clim_gpu

# 2. Rebuild host tools, iOS runtime, bundle, and paired AOT archives
bash ios/build-ios-deps.sh sim
bash ios/build-ios-deps.sh device
bash ios/build-ios-host-tools.sh
bash ios/build-ios-runtime.sh sim device
WISP=/path/to/wisp python3 ios/build-ios-bundle.py
bash ios/build-ios-aot.sh --regen host sim device

# 3. Host layout unit tests, VM stress harness (1,000 edits + GC1/GC2 + real Chat/Notes), and Gate E benchmark
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Iios/src/widgets \
  -isystem "${ENKI_DIR:-../enki-three}/pkg/axsys/include" \
  -isystem "${ENKI_DIR:-../enki-three}/pkg/plan/include" \
  -isystem "${ENKI_DIR:-../enki-three}/pkg/enki/include" \
  ios/src/widgets/shrine_widgets_layout.cpp ios/tools/test_widgets_layout.cpp \
  -o ios/build/host/test_widgets_layout && ./ios/build/host/test_widgets_layout
bash ios/build-widgets-vm-test.sh --run --bench

# 4. Regenerate Xcode projects (with standalone <App>WidgetsTests.xctest targets)
python3 ios/ShrineCLIM/gen_xcodeproj.py
python3 ios/gen_app_projects.py

# 5. Live iOS Simulator XCTests (9 tests: §4 layout, Dynamic Type, 100-edit reuse, IME/RTL, real bundle Chat + Notes)
env -u CC -u CXX -u LD -u CFLAGS -u CXXFLAGS -u LDFLAGS \
  DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer \
  xcodebuild test -project ios/ShrineChat/ShrineChat.xcodeproj -scheme ShrineChat \
  -configuration Release -destination 'platform=iOS Simulator,name=iPhone 17 Pro' \
  -only-testing:ShrineChatWidgetsTests CODE_SIGNING_ALLOWED=NO

# 6. Release simulator & device builds for both standalone apps
for app in ShrineChat ShrineDocs; do
  for sdk in iphonesimulator iphoneos; do
    env -u CC -u CXX -u LD -u CFLAGS -u CXXFLAGS -u LDFLAGS \
      DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer \
      xcodebuild -project "ios/$app/$app.xcodeproj" -scheme "$app" \
      -configuration Release -sdk "$sdk" CODE_SIGNING_ALLOWED=NO build
  done
done
```

## Gate E Measurements (Real `shuin-chat` Bundle)

Recorded against `ios/build/clim-ios.bundle` (265.5 MiB, 75,973 pins, 14,360 AOT-compiled laws):

- **Environment**: Apple M5 Pro, macOS 27.2.1, Xcode 27.3 (`27C47`), `iPhoneSimulator27.3.sdk` / `iPhoneOS27.3.sdk`, iOS Simulator `iPhone 17 Pro` (iOS 26.3), Release (`-O2`).
- **Host Release VM + Promotion + Validation Benchmark (`test_widgets_vm --bench`)**:
  - Cold pack load + AOT + `Hello`: `3636.77 ms`
  - First usable `shuin-chat` presentation (`Open`): `4013.21 ms` (total `7649.98 ms`)
  - Draft edits (`N = 200`): **p50 = `0.660 ms`**, **p95 = `0.747 ms`**, max = `11.496 ms`
  - Subtree reuse across draft edits: **`200/200` (100% pointer-identical `feed` & `switcher`, `cache_hits = 400`, `0` GC2 collections)**
  - Main-thread `StoreScope` read duration: **p50 = `1.3 µs`**, **p95 = `1.7 µs`**, max = `3.7 µs`
  - Real `goo_runtime/act` Sends (`N = 40`): **p50 = `9.730 ms`**, **p95 = `10.979 ms`**, max = `4869.715 ms` (single cold/GC outlier; `40/40` prior feed member nodes reused verbatim)
  - Live `PresentationOwner` count: `1` at steady state, `0` after teardown
  - 10-second idle sample: **`0` recurring VM drives**
- **Release iOS Simulator XCTests (`ShrineChatWidgetsTests`, 9/9 PASS)**:
  - Real `shuin-chat` mount: `store_scope_count = 1`, `store_scope_max_us = 0 µs`, `peak_mounted_cells = 4`, `live_owner_count = 1`, `0` recurring VM drives over idle window, `0` CLIM Metal frame submissions.
  - Real Notes `@pane` mount & immediate disconnect-while-busy teardown: `0` live external roots, `0` CLIM Metal frame submissions.
  - 100 consecutive UIKit draft edits: `list_resets = 0`, `cell_rebinds = 0`, `subtrees_skipped >= 200`.
- **Notes on remaining hardware measurements**: Direct side-by-side Metal Chat vs UIKit Chat scrolling hitch traces and on-device physical iPhone latency traces should be captured with Instruments on target hardware when a physical device is attached.

## Live 2-Node Grove Chat (`ShrineGroveChat` ↔ `x/grove-chat-server`)

`ShrineGroveChat` is a minimal standalone UIKit app built from the 3-way Grove resource split:

- `extras/mounts/grove-chat-contract`: shared interface, roles, norms, and abstract `send` stencil only (`@interface` / `@stencil #abstract`).
- `extras/mounts/grove-chat-server`: macOS host room (`room.grove`) and `post_message` stencil implementation only (`./x/grove-chat-server`).
- `extras/mounts/grove-chat-client`: mobile desk (`desk.grove`) importing **only** `grove-chat-contract` — zero server code (`grove-chat-server` / `room.grove`) is bundled in `ios/build/grove-chat-ios.bundle` (~114 MiB).

Both nodes communicate live over real encrypted Mesa UDP (cross-compiled `enki-mesa` on iOS + `persistent_workers` in Enki's actor executor + writable Silo bundle overlay on mobile).

```sh
# 1. Build minimal mobile bundle & paired AOT archives (sim + device)
WISP=/path/to/wisp python3 ios/build-grove-chat-bundle.py
AOT_BUNDLE=ios/build/grove-chat-ios.bundle \
  AOT_DIR=ios/build/aot-grove-chat \
  AOT_LIB_NAME=libgrove_chat_aot.a \
  AOT_OBJ_SUBDIR=aot_grove_chat \
  bash ios/build-ios-aot.sh sim device

# 2. Terminal 1 — Start the live macOS Grove Chat server (UDP 39701 -> client 39702)
WISP=/path/to/wisp ./x/grove-chat-server --port 39701 --client-host 127.0.0.1 --client-port 39702

# 3. Terminal 2 — Run the live 2-node iOS Simulator E2E test over real Mesa UDP
env -u CC -u CXX -u LD -u CFLAGS -u CXXFLAGS -u LDFLAGS \
  DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer \
  xcodebuild -project ios/ShrineGroveChat/ShrineGroveChat.xcodeproj \
  -scheme ShrineGroveChat -destination 'platform=iOS Simulator,name=iPhone 17 Pro' \
  -only-testing:ShrineGroveChatTests test
```

For a physical iPhone on LAN, start `x/grove-chat-server --client-host <IPHONE_LAN_IP>` and launch `ShrineGroveChat` with `-ShrineServerHost <MAC_LAN_IP>` (optional `-ShrineServerPort 39701 -ShrineClientPort 39702`).
