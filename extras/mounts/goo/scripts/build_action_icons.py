"""Rebuild the Petafab action icon texture from a local GPUI Kit checkout."""
import argparse
from pathlib import Path
import struct
import subprocess

PACKAGE = Path(__file__).resolve().parents[1]
ICONS = ('star', 'bell', 'inbox', 'check', 'close', 'maximize', 'eye',
         'chevron-down', 'loader', 'search', 'arrow-left', 'info', 'plus', 'ellipsis',
         'sun', 'asterisk', 'play', 'user', 'heart', 'copy',
         'chevron-right', 'chevron-up', 'chevrons-up-down', 'folder', 'folder-open',
         'file', 'calendar', 'globe', 'eye-off', 'circle-check', 'triangle-alert',
         'circle-x', 'building-2', 'chevron-left','github','save','undo-2','redo-2','settings-2','rotate-cw','settings','moon','map','bot','book-open','arrow-right','minimize','heart-off','hard-drive','file-text','ban','circle-alert','cpu','palette','arrow-up','arrow-down','external-link','delete','frame','circle-user','layout-dashboard','square-terminal','gallery-vertical-end','panel-left-close','panel-left-open','panel-right-close','panel-right-open','chart-pie',
         'window-minimize','window-maximize','window-restore','window-close')
ICON_COLUMNS = 32
ICON_ROWS = (len(ICONS)+ICON_COLUMNS-1)//ICON_COLUMNS


def build(checkout):
    assets = checkout/'crates/assets'
    tile = 32
    width = tile*ICON_COLUMNS
    height = tile*ICON_ROWS
    pixels = bytearray(width*height*4)
    for i,name in enumerate(ICONS):
        row,col=divmod(i,ICON_COLUMNS)
        svg = (assets/'assets/icons'/(name+'.svg')).read_text().replace('currentColor','#171717')
        png = subprocess.run(['rsvg-convert','-w',str(tile),'-h',str(tile)],
                             input=svg.encode(),capture_output=True,check=True).stdout
        rgba = subprocess.run(['magick','png:-','-depth','8','rgba:-'],
                              input=png,capture_output=True,check=True).stdout
        if len(rgba)!=tile*tile*4:
            raise ValueError(f'Unexpected RGBA dimensions for {name}')
        for y in range(tile):
            at = ((row*tile+y)*width+col*tile)*4
            pixels[at:at+tile*4] = rgba[y*tile*4:(y+1)*tile*4]
    (PACKAGE/'gallery/goobase-action-icons.rgba').write_bytes(struct.pack('<II',width,height)+pixels)
    # The rotating spinners are independent textures; their UVs turn around a
    # local center without sampling neighboring atlas cells.
    for name in ('loader','loader-circle'):
        size = 64
        source = assets/'assets/icons'/(name+'.svg')
        png = subprocess.run(['rsvg-convert','-w',str(size),'-h',str(size),source],
                             capture_output=True,check=True).stdout
        rgba = subprocess.run(['magick','png:-','-depth','8','rgba:-'],
                              input=png,capture_output=True,check=True).stdout
        (PACKAGE/'gallery'/('goobase-'+name+'.rgba')).write_bytes(struct.pack('<II',size,size)+rgba)
    (PACKAGE/'gallery/LICENSE-LUCIDE').write_bytes((assets/'LICENSE-LUCIDE').read_bytes())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkout',type=Path)
    build(parser.parse_args().checkout)
