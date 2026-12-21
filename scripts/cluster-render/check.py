"""Render and check real cluster commands on Linux (Python with Pillow).

Pass the licensed navigation resource tree using BMW_MAPS, rooted where
fs/sda0 would be. It stays outside the checkout. Pass the upstream executable
as a third argument to produce matched before/after views.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageDraw

PALETTE = {2: '#b4b4b4', 3: '#626264', 4: '#f4efe6', 5: '#b4b4b4',
           7: '#f4efe6', 8: '#707071', 10: '#080a0d', 11: '#e8402a'}
BACKGROUND = '#080a0d'
WIDE = (227, 161)
TURN = dict(status=1, type=8, dist_m=640, dist_text=2100, unit=6, road='Main Street', type2=-1)
LANES = '1o,1o+5h,5h,5h'
SHORT = ('Test track', 'Test artist')
LONG = ('An unusually long test title that must fit the available space', 'A long artist name')
ETA = dict(TURN, eta_text='12:34', eta_sec=600)
SCENES = {
    'startup-blank': dict(running=False),
    'idle-compass-range': dict(),
    'idle-no-compass': dict(switch='compass'),
    'idle-no-range': dict(switch='range'),
    'idle-disabled': dict(switch='idle'),
    'idle-no-speed': dict(switch='speed'),
    'idle-no-limit': dict(switch='limit'),
    'idle-missing-feeds': dict(measurements=False, gps=False, limit=0),
    'idle-range-slot-oil': dict(oil=True),
    'turn-arrow-distance-street': dict(nav=TURN),
    'approaching-turn-distance-bar': dict(nav=dict(TURN, dist_m=80)),
    'roundabout': dict(nav=dict(TURN, type=34, exitno=2, has_angle=1, angle=180, exits='90,180,270', dist_m=80)),
    'lanes-two': dict(nav=dict(TURN, lanes='1o,5h', branches='1o,1o+5h')),
    'lanes-four': dict(nav=dict(TURN, lanes='1o,5h,5h,5h', branches=LANES)),
    'lanes-eight': dict(nav=dict(TURN, lanes='1o,1o,1o,5h,5h,5h,1o,1o', branches='1o,1o,1o+' + LANES + ',1o,1o,1o')),
    'lanes-disabled': dict(nav=dict(TURN, lanes='1o,5h,5h,5h', branches=LANES), switch='lanes'),
    'us-speed-limit-plaque': dict(nav=TURN, us=True),
    'red-ring-speed-limit': dict(nav=TURN),
    'under-limit': dict(nav=TURN, mph=34),
    'over-limit-35-plus-five': dict(nav=TURN, mph=40),
    'below-warning-35-plus-four': dict(nav=TURN, mph=39),
    'over-limit-45-plus-ten': dict(nav=TURN, limit=45, mph=55),
    'below-warning-45-plus-nine': dict(nav=TURN, limit=45, mph=54),
    'unknown-speed-limit': dict(nav=TURN, limit=0),
    'now-playing-short': dict(nav=TURN, track=SHORT),
    'now-playing-long': dict(nav=TURN, track=LONG),
    'now-playing-disabled': dict(nav=TURN, track=SHORT, switch='music'),
    'eta': dict(nav=ETA),
    'eta-disabled': dict(nav=ETA, switch='eta'),
    'arrival': dict(nav=dict(TURN, status=3, type=39, dist_m=0, road='Destination')),
    'street-long': dict(nav=dict(TURN, road='North Northwest Industrial Boulevard')),
    'street-disabled': dict(nav=TURN, switch='street'),
}
PAIRS = {'startup-blank', 'idle-compass-range', 'turn-arrow-distance-street',
         'approaching-turn-distance-bar', 'roundabout', 'lanes-two', 'lanes-four',
         'lanes-eight', 'red-ring-speed-limit', 'now-playing-short', 'eta', 'arrival', 'street-long'}


def capture(binary, *, guide=True, nav=None, switch='', running=True, limit=35, mph=38,
            oil=False, us=False, track=None, measurements=True, gps=True):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        ram = root / 'fs/ram3'
        pkg = root / 'var/opt/hmi/data/rw/NbtAndroidAutoRT'
        pkg.mkdir(parents=True)
        (ram / 'nbt-aa-native').mkdir(parents=True)
        maps = os.environ.get('BMW_MAPS')
        if maps and not (root / 'fs/sda0').exists():
            (root / 'fs/sda0').symlink_to(Path(maps).resolve(), target_is_directory=True)
        if guide:
            (pkg / 'cluster-6wa-guide').write_text('us\n' if us else '')
        if switch:
            (pkg / ('no-6wa-' + switch)).touch()
        if oil:
            (pkg / 'cluster-range-slot').write_text('oil\n')
        (pkg / 'decoder.speedlimit').write_text('cluster\n')
        (pkg / 'decoder.screennav').touch()
        (pkg / "hud-lanes").touch()
        if running:
            (ram / 'nbt-aa-state').write_text('state=running\nkind=android\n')
        if gps:
            # Synthetic nonzero GPS fix. The renderer displays only its heading.
            (ram / 'nbt-aa-gps').write_text('1 1 21000 315000000 1 0 0\n')
        if track:
            (ram / 'nbt-aa-media').write_text('2\n')
            (ram / 'nbt-aa-nowplaying').write_text('\n'.join(track) + '\n')
        if nav:
            # A synthetic screen-nav source lets the same sign feed reach the
            # upstream renderer as well as the guide.
            (ram / 'nbt-aa-native/nav.state').write_text(
                ''.join(f'{k}={v}\n' for k, v in dict(nav, src='screen').items()))
        if limit:
            (ram / 'nbt-aa-speedlimit').write_text(f'limit={limit}\nalert=0\n')
        trip = ram / 'nbt-aa-trip'
        if measurements:
            trip.write_text(f'driving.speedActual {{"speedActual":{mph * 1.609344}}}\n'
                            'sensors.fuel {"fuel":{"range":502}}\nengine.temperature {"temperature":{"oil":96}}\n')
        snapshot = root / 'model.json'
        seconds = '3' if mph >= (limit + (5 if limit <= 35 else 10)) and limit > 0 else '1'
        with (root / 'stdout').open('w') as log:
            with subprocess.Popen([binary, '--6wa', '--seconds', seconds],
                                  env=dict(os.environ, SIM_ROOT=tmp, SIM_OUT=str(snapshot)),
                                  stdout=log, stderr=subprocess.STDOUT) as proc:
                deadline = time.monotonic() + 15
                while proc.poll() is None:
                    if time.monotonic() > deadline:
                        proc.kill()
                        raise TimeoutError('cluster render')
                    if measurements:
                        trip.touch()
                    time.sleep(.1)
                if proc.returncode:
                    raise RuntimeError((root / 'stdout').read_text())
        return json.loads(snapshot.read_text()), (root / 'stdout').read_text()


def items(model, buffers=('9', '10')):
    if not model.get('1', {}).get('vis'):
        return []
    return [item for area in buffers if model.get(area, {}).get('vis') for item in model[area]['items']]


def native_text(model, instance):
    area = model.get(str(instance), {})
    return area.get('text', '') if area.get('vis') and model.get('1', {}).get('vis') else ''


def render(model, name, out, title, *, palette=False):
    image = Image.new('RGB', WIDE, BACKGROUND)
    draw = ImageDraw.Draw(image)
    for item in items(model):
        colour = PALETTE.get(item['c'])
        if not colour or not item['p']:
            continue
        coords = list(zip(item['p'][::2], item['p'][1::2]))
        if item['t'] == 3:
            draw.polygon(coords, fill=colour)
        elif len(coords) > 1:
            draw.line(coords, fill=colour, width=max(1, item['w']))
    if palette:
        image.save(out / f'{name}-rendering.png')
        return
    # The KOMBI supplies the typeface and bar shape. Show their actual values
    # underneath the native-size vector field, using a plain caption font.
    card = Image.new('RGB', (337, 240), '#1c2026')
    card.paste(image, (55, 25))
    draw = ImageDraw.Draw(card)
    draw.text((8, 7), title + ' · host rendering', fill='white')
    street = native_text(model, 2).strip()
    distance = (native_text(model, 3) + ' ' + native_text(model, 4)).strip()
    area = model.get('22', {})
    bar = area.get('bar', -1) if area.get('vis') and model.get('1', {}).get('vis') else -1
    draw.text((8, 190), f'Street: {street or "(none)"}   Distance: {distance or "(none)"}', fill='white')
    draw.text((8, 207), f'Distance bar: {bar}/255' if bar >= 0 else 'Distance bar: hidden', fill='white')
    draw.text((8, 223), 'Day palette · simulated display', fill='#b4b4b4')
    card.save(out / f'{name}-rendering.png')


def pair(name, out):
    before = Image.open(out / f'{name}-upstream-rendering.png')
    after = Image.open(out / f'{name}-rendering.png')
    merged = Image.new('RGB', (before.width + after.width, before.height))
    merged.paste(before, (0, 0))
    merged.paste(after, (before.width, 0))
    merged.save(out / f'{name}-comparison-rendering.png')


def contact_sheet(out):
    cards = [Image.open(out / f'{name}-rendering.png') for name in SCENES]
    width, height = cards[0].size
    sheet = Image.new('RGB', (width * 4, (height + 22) * ((len(cards) + 3) // 4)), '#101216')
    draw = ImageDraw.Draw(sheet)
    for i, (name, card) in enumerate(zip(SCENES, cards)):
        x, y = width * (i % 4), (height + 22) * (i // 4)
        draw.text((x + 8, y + 4), name, fill='white')
        sheet.paste(card, (x, y + 22))
    sheet.save(out / 'guide-contact-sheet-rendering.png')


def main():
    binary, out = sys.argv[1], Path(sys.argv[2])
    upstream = sys.argv[3] if len(sys.argv) > 3 else None
    out.mkdir(parents=True, exist_ok=True)

    def check(name):
        options = SCENES[name]
        model, log = capture(binary, **options)
        visible = items(model)
        if name in ('startup-blank', 'idle-disabled', 'idle-missing-feeds'):
            assert not visible, name
        else:
            assert visible, (name, log)
        if name.startswith(('over-limit', 'below-warning')):
            red_speed = any(item['c'] == 11 and min(item["p"][1::2]) >= 51 for item in visible)
            assert red_speed == name.startswith('over-limit'), name
        if name == 'street-disabled':
            assert not native_text(model, 2), name
        if name == 'approaching-turn-distance-bar':
            assert model['22']['vis'] and 0 <= model['22']['bar'] <= 255, name
        if name.startswith('lanes-') and name != 'lanes-disabled' and os.environ.get('BMW_MAPS'):
            assert any(item['c'] == 3 for item in visible), (name, 'no lane background')
        render(model, name, out, '6WA guide')
        if upstream and name in PAIRS:
            base, log = capture(upstream, guide=False, **options)
            if options.get('nav') and os.environ.get('BMW_MAPS'):
                assert "BMW's shapes" in log and items(base), (name, log)
            render(base, name + '-upstream', out, 'Upstream BMW layout')
            pair(name, out)
        return name

    with ThreadPoolExecutor(max_workers=8) as pool:
        for name in pool.map(check, SCENES):
            print('ok', name)
    contact_sheet(out)


if __name__ == '__main__':
    main()
