#!/usr/bin/env python3
"""Cache the upstream showcase's original images locally for offline comparisons.

Requires curl and ImageMagick. The gallery renders alt text for missing assets.
"""
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

CACHE = Path(__file__).resolve().parents[1] / "gallery/images"
SOURCES = {
    'https://pub.lbkrs.com/files/202503/vEnnmgUM6bo362ya/sdk.svg': ('goobase-sdk', 480),
    'https://raw.githubusercontent.com/longbridge/gpui-kit/main/website/public/logo.svg': ('goobase-kit-logo', 224),
    'https://github.com/longbridge/gpui-kit/actions/workflows/ci.yml/badge.svg': ('goobase-kit-ci', 240),
    'https://docs.rs/gpui-kit/badge.svg': ('goobase-kit-docs', 240),
    'https://img.shields.io/crates/v/gpui-kit.svg': ('goobase-kit-version', 240),
    'https://avatars.githubusercontent.com/u/5518': ('avatar-5518', 64),
    'https://avatars.githubusercontent.com/u/28998859': ('avatar-28998859', 64),
    'https://avatars.githubusercontent.com/u/20092316': ('avatar-20092316', 80),
    'https://avatars.githubusercontent.com/u/22312482': ('avatar-22312482', 80),
    'https://avatars.githubusercontent.com/u/150917089': ('avatar-150917089', 80),
    'https://avatars.githubusercontent.com/u/5518?v=4': ('avatar-5518-large', 160),
    'https://avatars.githubusercontent.com/u/20092316?v=4': ('avatar-20092316-large', 160),
    'https://rust-lang.org/static/images/rust-logo-blk.svg': ('rust-logo', 160),
    'https://miro.medium.com/v2/resize:fit:1400/format:webp/1*WgEz5f3n3lD7MfC7NeQGOA.jpeg': ('rust-comic', 1000),
    'https://miro.medium.com/v2/resize:fit:1400/format:webp/1*sOTh1aAl32jxKNuGO0TOcA.png': ('article-illustration', 1000),
    'https://miro.medium.com/v2/resize:fit:1400/format:webp/1*QY36p64kSGfBQsIFci8WBw.png': ('language-illustration', 1000),
}


def main():
    CACHE.mkdir(parents=True, exist_ok=True)
    failures = 0
    with TemporaryDirectory(dir=CACHE) as temp:
        folder = Path(temp)
        for url, (key, limit) in SOURCES.items():
            if (CACHE / (key + ".rgba")).is_file():
                continue
            src, dest = folder / 'source', folder / (key + '.rgba')
            try:
                subprocess.run(['curl', '--fail', '--silent', '--show-error', '--location', '--proto', '=https',
                                '--proto-redir', '=https', '--max-time', '20', '--max-filesize', '8388608',
                                '--output', str(src), url], check=True)
                args = ['magick', '-background', 'none', str(src) + '[0]', '-auto-orient',
                        '-resize', f'{limit}x{limit}>', '-colorspace', 'sRGB', '-alpha', 'on', '-depth', '8']
                width, height = map(int, subprocess.check_output(args + ['-format', '%w %h', 'info:']).split())
                pixels = subprocess.check_output(args + ['rgba:-'])
                if not (0 < width <= limit and 0 < height <= limit and len(pixels) == width * height * 4):
                    raise ValueError('unexpected raster dimensions')
                dest.write_bytes(struct.pack('<II', width, height) + pixels)
                dest.replace(CACHE / dest.name)
                print(f'{key} {width} × {height}')
            except (OSError, ValueError, subprocess.CalledProcessError) as exc:
                failures += 1
                print(f'{key}: {exc}', file=sys.stderr)
    return int(bool(failures))


if __name__ == '__main__':
    raise SystemExit(main())
