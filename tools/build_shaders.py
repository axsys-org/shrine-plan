#!/usr/bin/env python3
"""Compile src/foil/clim/shaders/medium.slang into Vulkan (.shader) and optionally Metal (.metallib)."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


HB_FETCH_OLD = re.compile(
    r"int4\s+hb_gpu_fetch\s*\(\s*int\s+offset\s*\)\s*\{\s*return\s+hb_gpu_atlas\[offset\]\s*;\s*\}",
    re.S,
)

HB_FETCH_NEW = """static uint2* g_hb_gpu_atlas;
int4 hb_gpu_fetch(int offset)
{
  // Unpack little-endian rgba16i (4 x int16) from two uint32 words via 64-bit GPU pointer.
  uint2 w = g_hb_gpu_atlas[offset];
  return int4(int(w.x << 16u) >> 16, int(w.x) >> 16,
              int(w.y << 16u) >> 16, int(w.y) >> 16);
}"""


def run(cmd):
    res = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(res.stdout)
        sys.stderr.write(res.stderr)
        raise RuntimeError(f"command failed ({res.returncode}): {' '.join(str(c) for c in cmd)}")
    return res


def generate_hb_inc(shader_dump, gen_dir):
    run([shader_dump, "hlsl", gen_dir])
    hlsl_frag = (gen_dir / "hb_gpu_fragment.hlsl.inc").read_text(encoding="utf-8")
    patched, count = HB_FETCH_OLD.subn(HB_FETCH_NEW, hlsl_frag, count=1)
    if count != 1:
        raise RuntimeError("failed to patch hb_gpu_fetch in hb_gpu_fragment.hlsl.inc")
    (gen_dir / "hb_gpu_fragment.slang.inc").write_text(patched, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, help="Path to medium.slang")
    parser.add_argument("--out-dir", required=True, help="Output directory for compiled shaders")
    parser.add_argument("--nogfx-root", required=True, help="Installed nogfx package prefix")
    parser.add_argument("--slangc", default="slangc")
    parser.add_argument("--spirv-val", default="spirv-val")
    parser.add_argument("--spirv-opt", default="spirv-opt")
    parser.add_argument("--vulkan", action="store_true", help="Build Vulkan .shader packages")
    parser.add_argument("--metal", action="store_true", help="Build macOS Metal 4 .metallib")
    parser.add_argument("--xcrun", default="/usr/bin/xcrun")
    args = parser.parse_args()

    if not args.vulkan and not args.metal:
        args.vulkan = True

    nogfx_root = Path(args.nogfx_root)
    shader_dump = nogfx_root / "bin" / "shrine_shader_dump"
    compile_shader = nogfx_root / "share" / "nogfx" / "tools" / "compile_shader.py"
    nogfx_shader_inc = nogfx_root / "share" / "nogfx" / "shader"
    source = Path(args.source).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="shrine-shaders-") as td:
        gen_dir = Path(td)
        generate_hb_inc(shader_dump, gen_dir)

        if args.vulkan:
            for stage, entry, filename in [
                ("vertex", "medium_vertex", "medium.vert.shader"),
                ("fragment", "medium_fragment", "medium.frag.shader"),
            ]:
                out_path = out_dir / filename
                run([
                    sys.executable,
                    compile_shader,
                    source,
                    "-o",
                    out_path,
                    "--entry",
                    entry,
                    "--stage",
                    stage,
                    "--slang",
                    args.slangc,
                    "--spirv-val",
                    args.spirv_val,
                    "--spirv-opt",
                    args.spirv_opt,
                    "--descriptor-buffer-fallback",
                    "--",
                    f"-I{nogfx_shader_inc}",
                    f"-I{gen_dir}",
                ])
                print(f"built {out_path} ({out_path.stat().st_size} bytes)")

        if args.metal:
            msl_path = gen_dir / "medium.slang.metal"
            air_path = gen_dir / "medium.air"
            metallib_path = out_dir / "medium.metallib"
            run([
                args.slangc,
                source,
                "-target",
                "metal",
                "-DNOGRAPHICSAPI_METAL",
                "-matrix-layout-row-major",
                "-O3",
                "-entry",
                "medium_vertex",
                "-stage",
                "vertex",
                "-entry",
                "medium_fragment",
                "-stage",
                "fragment",
                f"-I{nogfx_shader_inc}",
                f"-I{gen_dir}",
                "-o",
                msl_path,
            ])
            env = os.environ.copy()
            for var in ("SDKROOT", "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET"):
                env.pop(var, None)
            subprocess.run(
                [args.xcrun, "-sdk", "macosx", "metal", "-std=metal4.0",
                 "-target", "air64-apple-macos26.0", "-c", str(msl_path), "-o", str(air_path)],
                env=env,
                check=True,
            )
            subprocess.run(
                [args.xcrun, "-sdk", "macosx", "metallib", str(air_path), "-o", str(metallib_path)],
                env=env,
                check=True,
            )
            print(f"built {metallib_path} ({metallib_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
