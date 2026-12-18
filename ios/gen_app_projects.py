#!/usr/bin/env python3
"""Generates standalone Xcode projects for focused Shrine iOS apps
(ShrineDocs and ShrineChat), sharing ShrineApp.mm, clim-ios.bundle,
and prebuilt sim/device native + AOT static libraries."""
from pathlib import Path

IOS_DIR = Path(__file__).resolve().parent

APPS = [
    ("ShrineDocs", "io.shrine.docs"),
    ("ShrineChat", "io.shrine.chat"),
]

TEMPLATE = (IOS_DIR / "ShrineCLIM" / "gen_xcodeproj.py").read_text()

for app_name, bundle_id in APPS:
    app_dir = IOS_DIR / app_name
    proj_dir = app_dir / f"{app_name}.xcodeproj"
    scheme_dir = proj_dir / "xcshareddata" / "xcschemes"
    proj_dir.mkdir(parents=True, exist_ok=True)
    scheme_dir.mkdir(parents=True, exist_ok=True)

    # Extract PBXPROJ and SCHEME templates from ShrineCLIM/gen_xcodeproj.py
    ns = {}
    exec(
        TEMPLATE.split("(PROJ_DIR /")[0]
        .replace("Path(__file__).resolve().parent", f"Path({str(app_dir)!r})")
        .replace('PROJ_DIR = APP_DIR / "ShrineCLIM.xcodeproj"', f'PROJ_DIR = APP_DIR / "{app_name}.xcodeproj"'),
        ns,
    )
    pbx = ns["PBXPROJ"]
    pbx = pbx.replace("ShrineCLIM", app_name)
    pbx = pbx.replace("io.shrine.clim", bundle_id)
    pbx = pbx.replace(
        'path = ShrineApp.mm; sourceTree = "<group>";',
        'name = ShrineApp.mm; path = "../ShrineCLIM/ShrineApp.mm"; sourceTree = "<group>";',
    )
    scheme = ns["SCHEME"].replace("ShrineCLIM", app_name)

    (proj_dir / "project.pbxproj").write_text(pbx)
    (scheme_dir / f"{app_name}.xcscheme").write_text(scheme)
    print(f"Generated {proj_dir} ({bundle_id})")
