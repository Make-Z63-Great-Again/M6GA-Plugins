#!/usr/bin/env python3
"""Build a local Z6III C2.01 index or resolve named styles into Installer theme.json.

Run in this directory, with PORT pointing at a matching Port source checkout:
  python -B resource_index.py --port PORT -o index.json
  python -B resource_index.py --port PORT -q 0x31b9
  python -B resource_index.py --port PORT --map bindings.json --theme carbon.json -o theme.json
  python -B resource_index.py --port PORT -q PHOTO_AF
  python -B resource_index.py --port PORT -q PHOTO_AF --data RECORDS --base ADDRESS
  python -B resource_index.py --port PORT -q icon:100 --data RECORDS --base ADDRESS
  python -B resource_index.py --port PORT --data RECORDS --base ADDRESS --theme title.json

ADDRESS is the address of byte zero of a local, contiguous resource slice (decimal
or 0x...). For one complete screen, use its screen value, including the final
record in the file. Only metadata is output. Keep local inputs and exports out
of source control. Without a Port pin, the user must verify the input version.

The map is user evidence, never inferred from IDs. In addition to bindings.json:
  {"myIcon":{"kind":"icon","slot":100,"mask":false},
   "myTitle":{"kind":"element","menu":"Z63_VN_PAGE_FILE","element":N}}
Supply a confirmed N. Alternatively use numeric screen and places instead of menu.
An icon/font style takes a project-relative file. Supply your own matching assets.
Use kind gradient with rgba for a gradient stop. The optional top-level background
uses the Installer file/tab object. Only the generated file is an Installer project.
Element styles take landscape and/or portrait rectangles. Unspecified orientation
is retained from the local records. A slot change affects every use of that slot.
"""
import argparse
import json
import re
import struct
import sys
import zlib
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def integer(n, lo, hi, what):
    require(type(n) is int and lo <= n <= hi, f"{what} must be {lo}..{hi}")
    return n


def source(path):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="utf-8"), flags=re.S)


NUMBER = r"(0[xX][0-9a-fA-F]+|[0-9]+)[uU]?"


def defines(text):
    pattern = r"^\s*#define\s+(\w+)[ \t]+(?:\w+\()?" + NUMBER + r"\)?[ \t]*$"
    return {name: int(value, 0) for name, value in re.findall(pattern, text, re.M)}


def constant(text, name):
    values = re.findall(r"\b" + name + r"\s*=\s*" + NUMBER + r"\s*[,}]", text)
    require(len(values) == 1, f"missing or ambiguous Port constant {name}")
    return int(values[0], 0)


def pairs(profile, name, count):
    match = re.search(rf"\btheme_{name}\[\w+\]\s*=\s*\{{(.*?)\}};", profile, re.S)
    require(match, f"missing theme_{name}")
    pair = rf"\{{\s*{NUMBER}\s*,\s*{NUMBER}\s*\}}"
    table = match[1]
    require(re.fullmatch(rf"\s*(?:{pair}\s*,\s*)*{pair}\s*,?\s*", table), f"invalid {name} table")
    rows = [(int(a, 0), int(b, 0)) for a, b in re.findall(pair, table)]
    require(len(rows) == count and count > 0, f"wrong {name} count")
    return rows


def build_index(port):
    platform = port / 'src/platform/z63_c201'
    folder = platform / 'module_services'
    profile = source(folder / 'z63_theme_profile.h')
    camera = source(folder / 'ui_theme.c')
    limits = source(folder / 'core/ui_theme_internal.h')
    abi = defines(source(folder / 'port_abi/port_ui_theme.h'))
    values = defines(profile + '\n' + source(folder / 'ms_addrs.h'))
    stride = constant(camera, 'record_bytes')
    offset = constant(camera, 'rectangles_at')
    require(offset + 16 <= stride, 'invalid rectangle offset')
    ranges = {kind: [0, constant(camera, field) - 1] for kind, field in
              [('color', 'colours'), ('gradient', 'gradients'), ('icon', 'icons'), ('font', 'fonts')]}
    require(all(end >= 0 for _, end in ranges.values()), 'invalid slot count')
    screens = {}
    for screen, count in pairs(profile, 'screen', values['THEME_SCREENS']):
        require(0 < screen <= 0xffffffff and screen not in screens and 0 < count <= 6000,
                'invalid or duplicate screen')
        screens[screen] = dict(screen=screen, elements=count, places=[], crc=None)
    ordered = list(screens.values())
    places = {}
    last = -1
    # fx_theme_screen_of uses indices into the descriptor table, not byte offsets.
    require(re.search(r'Z63_THEME_DESCRIPTORS\s*\+\s*8u?\s*\*\s*theme_place\[mid\]\.at', camera),
            'unsupported place encoding')
    for at, idx in pairs(profile, 'place', values['THEME_PLACES']):
        require(last < at <= 65535 and idx < len(ordered), 'invalid place ordering or screen reference')
        last = at
        place = values['Z63_THEME_DESCRIPTORS'] + 8 * at
        integer(place, 1, 0xffffffff, 'place')
        places[place] = ordered[idx]
        ordered[idx]['places'].append(place)
    require(all(s['places'] for s in ordered), 'unreferenced screen')
    index = dict(camera='Z6III C2.01', ranges=ranges, recordBytes=stride, rectanglesAt=offset,
                 sources=['z63_theme_profile.h', 'ms_addrs.h', 'ui_theme.c', 'fenestra_native_menu.h'],
                 limits=dict(screens=constant(limits, 'SCREENS_MAX'), places=constant(limits, 'PLACES_MAX'),
                             perScreen=abi['PORT_THEME_PLACES_MAX']), screens=ordered, controls={})
    index['tables'] = {kind: (values[f'Z63_THEME_{key}_TABLE'], values[f'THEME_{key}_CRC'])
                       for kind, key in [('icon', 'ICON'), ('color', 'COLOUR'), ('gradient', 'GRADIENT')]}
    native_controls(port, platform / 'native_menus', index, places, values['Z63_THEME_DESCRIPTORS_RAM'])
    documented_controls(port, index['controls'])
    return index


def native_controls(port, folder, index, places, ram):
    controls = index['controls']
    # FxNativeDescriptor.header follows two uint32_t fields. Check the declaration
    # before joining its RAM location to the Port's firmware-relative place.
    header = source(port / 'include/fenestra_native_menu.h')
    require(re.search(r'struct\s*\{\s*uint32_t\s+flags\s*,\s*reserved\s*;\s*uintptr_t\s+header\s*,[^{}]+\}\s*FxNativeDescriptor;', header),
            'unsupported FxNativeDescriptor')
    for family in ('video', 'photo', 'monitor', 'ai'):
        file = folder / f'{family}_native_pages_addrs.h'
        d = defines(source(file))

        def page(symbol, prefix, identity, label, rows, widgets=()):
            suffix = 'VA' if family in ('video', 'ai') else 'ADDR'
            place = d[f'{prefix}_DESC_{suffix}'] + 8 - ram
            require(place in places, f'{symbol}: descriptor outside profile')
            screen = places[place]
            size = (screen['elements'] + 1) * index['recordBytes']
            require(d.get(f'{prefix}_HEADER_{suffix}', screen['screen']) == screen['screen'] and
                    d.get(f'{prefix}_HEADER_BYTES', size) == size, f'{symbol}: header mismatch')
            if f'{prefix}_HEADER_FNV' in d:
                screen['fnv'] = d[f'{prefix}_HEADER_FNV']
            group = d[identity] if family == 'ai' else d[identity] & 0xffff
            require(group == 2 and (family == 'ai' or d[identity] >> 16 == d[symbol]), f'{symbol}: page mismatch')
            context = dict(group=group, page=d[symbol], screen=screen['screen'], place=place,
                           label=label, source=file.name)
            controls[symbol] = dict(kind='menu', **context)
            for key in rows:
                controls[key] = dict(kind='row', row=d[key], **context)
            for key in widgets:
                controls[key] = dict(kind='widget', widget=d[key], **context)

        if family == 'video':
            page('Z63_VN_PAGE_ROOT', 'Z63_VN_ROOT', 'Z63_VN_IDENT_ROOT', '视频拍摄菜单',
                 ['Z63_VN_ROW_NRAW_STOCK', 'Z63_VN_ROW_ISO_STOCK'])
            for key, label in [('FILE', '视频文件类型'), ('TONE', '视频色调模式')]:
                rows = ['Z63_VN_STOCK_' + r for r in ('PR_HQ', 'HV10', 'HV8', 'RAW_A', 'RAW_B')] if key == 'FILE' else []
                page('Z63_VN_PAGE_' + key, 'Z63_VN_' + key, 'Z63_VN_IDENT_' + key, label, rows,
                     [f'Z63_VN_WIDGET_{key}_{w}' for w in ('LABEL', 'FRAME', 'AREA')])
        elif family == 'photo':
            for key, label in [('IMAGE', '照片图像区域入口'), ('AREA', '照片图像区域'), ('TONE', '照片色调模式')]:
                prefix = 'Z63_PNP_' + key
                page(f'Z63_PNP_PAGE_{key}_ID', prefix, 'Z63_PNP_IDENTITY_' + key, label,
                     [f'{prefix}_ROW{i}_ID' for i in range(d[prefix + '_STOCK_COUNT'])])
            for key, hint in re.findall(r'#define\s+(Z63_PNP_\w+_ROW\d+_ID)[^\n]*?/\* (.*?) \*/',
                                        file.read_text(encoding='utf-8')):
                controls[key]['label'] += ' ' + hint
        elif family == 'monitor':
            page('Z63_MNP_MONITOR_PAGE_ID', 'Z63_MNP_MONITOR', 'Z63_MNP_MONITOR_IDENTITY',
                 '监视器', ['Z63_MNP_VIEW_ASSIST_ROW_ID', 'Z63_MNP_BL_ROW_ID'])
            controls['Z63_MNP_VIEW_ASSIST_ROW_ID']['label'] += ' View Assist'
            controls['Z63_MNP_BL_ROW_ID']['label'] += ' Blacklevel'
        else:
            for key, name in [('PHOTO', 'PHOTO_AF'), ('IMENU', 'IMENU_AF'), ('V169', 'VIDEO_169'), ('V16A', 'VIDEO_16A')]:
                prefix = 'Z63_AI_NAT_' + key
                count = d['Z63_AI_NAT_VIDEO169_ROWS' if key == 'V169' else 'Z63_AI_NAT_SUBJECT_ROWS']
                page('Z63_AI_NATIVE_PAGE_' + name, prefix, 'Z63_AI_NATIVE_MENU_GROUP', 'AF ' + name,
                     [f'{prefix}_RID_{i}' for i in range(count)])
            # fxi_ai_build_model_page copies the photo AF header and replaces this title.
            title, remainder = divmod(d['Z63_AI_NAT_HEADER_TITLE_OFF'], index['recordBytes'])
            donor = controls['Z63_AI_NATIVE_PAGE_PHOTO_AF']
            require(not remainder and title < places[donor['place']]['elements'], 'invalid AF title offset')
            controls['Z63_AI_NAT_HEADER_TITLE_OFF'] = dict(donor, kind='element', element=title,
                                                          places=[donor['place']], label='照片 AF 标题')


def documented_controls(port, controls):
    # Only explicit stock references in the Port's semantic table. Never derive a
    # screen from a neighboring page, or turn reserved/extension IDs into rows.
    doc = port / 'docs/dev/MENU-V3-NATIVE-PRIMITIVES.md'
    pages = {(c['group'], c['page']): c for c in controls.values() if c['kind'] == 'menu'}
    rows = {(c['group'], c['page'], c['row']): c for c in controls.values() if c['kind'] == 'row'}
    for line in doc.read_text(encoding='utf-8').splitlines():
        m = re.fullmatch(r'\| `([0-9]+):(0x[\da-fA-F]+)` \| ([^|]+) \| (.+) \|', line)
        if not m:
            continue
        group, page = int(m[1]), int(m[2], 16)
        name = f'menu_{group}_{page:04x}'
        menu = pages.get((group, page))
        if menu is None:
            menu = dict(kind='menu', group=group, page=page, label=m[3], source=doc.name)
            controls[name] = menu
        for part in m[4].split('；'):
            stock = re.search(r'(?:^|：)原厂(?:参考行)?\s+(.+)', part)
            if not stock:
                continue
            for value, label in re.findall(r'`(0x[\da-fA-F]+)`(?:（([^）]+)）)?', stock[1]):
                row = int(value, 16)
                existing = rows.get((group, page, row))
                if existing is None:
                    controls[f'{name}_{row:04x}'] = dict(menu, kind='row', row=row, source=doc.name,
                                                        label=(menu['label'] + ' ' + label).strip())
                elif label and label not in existing['label']:
                    existing['label'] += ' ' + label


def slot_metadata(index, data, base, length):
    """Match Port table CRCs. Never export image data or pointers to PNG payloads."""
    slots = {}
    for kind, (address, checksum) in index.get('tables', {}).items():
        count = index['ranges'][kind][1] + 1
        start, size = address - base, count * (24 if kind == 'icon' else 4)
        if start < 0 or start + size > length:
            continue
        data.seek(start)
        raw = data.read(size)
        require(len(raw) == size and zlib.crc32(raw) == checksum, f'{kind}: table CRC mismatch')
        if kind != 'icon':
            slots[kind] = [f'#{rgba:08X}' for (rgba,) in struct.iter_unpack('<I', raw)]
            continue
        icons = []
        for flags, size, pointer in struct.iter_unpack('<II8xQ', raw):
            entry = dict(mask=bool(flags & 256))
            icons.append(entry)
            if size < 33 or not 0 <= pointer - base <= length - 33:
                continue
            data.seek(pointer - base)
            header = data.read(33)
            if header[:16] == b'\x89PNG\r\n\x1a\n\0\0\0\rIHDR' and not header[28]:
                w, h, depth, color_type = struct.unpack_from('>IIBB', header, 16)
                entry.update(width=w, height=h, bitDepth=depth, colorType=color_type)
        slots[kind] = icons
    return slots


def add_records(index, path, base):
    """Read only the profiled records covered by the supplied slice, never its payload as a whole."""
    integer(base, 0, 0xffffffff, 'base')
    stride = index['recordBytes']
    found = 0
    with path.open('rb') as data:
        length = data.seek(0, 2)
        slots = slot_metadata(index, data, base, length)
        if slots:
            index['slots'] = slots
        for s in index['screens']:
            start = s['screen'] - base
            size = (s['elements'] + 1) * stride
            if start < 0 or start + size > length:
                continue
            data.seek(start)
            raw = data.read(size)
            require(len(raw) == size, 'short screen read')
            if 'fnv' in s:
                h = 2166136261
                for byte in raw:
                    h = ((h ^ byte) * 16777619) & 0xffffffff
                require(h == s['fnv'], f"screen {s['screen']}: Port header hash mismatch")
            s['crc'] = zlib.crc32(raw)
            s['rectangles'] = []
            for i in range(s['elements']):
                coords = struct.unpack_from('<8h', raw, i * stride + index['rectanglesAt'])
                s['rectangles'].append(dict(element=i, landscape=list(coords[:4]), portrait=list(coords[4:])))
            found += 1
    require(found or slots, 'no complete screen or table in --data, check --base and final record')


def fields(obj, allowed, name):
    require(isinstance(obj, dict) and obj.keys() <= set(allowed.split()), f'invalid fields in {name}')


def add_bindings(index, bindings):
    controls = index['controls']
    screens = {s['screen']: s for s in index['screens']}
    for name, entry in bindings.items():
        require(name.strip() and name not in controls, f'empty or duplicate control: {name}')
        kind = entry['kind']
        if kind == 'element':
            if 'menu' in entry:
                fields(entry, 'kind menu element', name)
                menu = controls[entry['menu']]
                require(menu['kind'] == 'menu' and 'screen' in menu, f'{name}: expected a menu with a known screen')
                screen, places = menu['screen'], [menu['place']]
            else:
                fields(entry, 'kind screen places element', name)
                screen = integer(entry['screen'], 1, 0xffffffff, name)
                places = entry['places']
            s = screens[screen]
            require(isinstance(places, list) and 1 <= len(places) <= index['limits']['perScreen'] and
                    all(type(p) is int and p in s['places'] for p in places) and len(set(places)) == len(places),
                    f'{name}: invalid, duplicate or unrelated place')
            n = integer(entry['element'], 0, s['elements'] - 1, name)
            controls[name] = dict(kind=kind, screen=screen, places=sorted(places), element=n, source='user')
        else:
            fields(entry, 'kind slot mask' if kind == 'icon' else 'kind slot', name)
            require(kind in index['ranges'], f'{name}: unknown slot kind')
            integer(entry['slot'], *index['ranges'][kind], name)
            if kind == 'icon':
                require(type(entry.get('mask')) is bool, f'{name}: explicit mask required')
            controls[name] = dict(entry, source='user')


def query(index, term):
    slot = re.fullmatch(r'(icon|color|gradient):([0-9]+)', term.lower())
    if slot:
        kind, n = slot[1], int(slot[2])
        integer(n, *index['ranges'][kind], kind)
        require(kind in index.get('slots', {}), 'supply the complete table using --data and --base')
        return dict(kind=kind, slot=n, value=index['slots'][kind][n])
    number = int(term, 16 if term.lower().startswith('0x') else 10) if re.fullmatch(r'0[xX][\da-fA-F]+|\d+', term) else None
    key = term.casefold()
    selected = {}
    for name, c in index['controls'].items():
        if number is None:
            match = key in f"{name} {c.get('label', '')} {c['kind']}".casefold()
        else:
            match = (any(number == c.get(k) for k in ('screen', 'place', 'page', 'row', 'widget', 'slot'))
                     or number in c.get('places', []))
        if match:
            selected[name] = c
    ids = {c.get('screen') for c in selected.values()}
    screens = [s for s in index['screens'] if s['screen'] in ids or number == s['screen'] or number in s['places']]
    result = dict(index, screens=screens, controls=selected)
    result.pop('slots', None)
    return result


def color(value):
    require(re.fullmatch(r'#[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?', value), 'expected #RRGGBB or #RRGGBBAA')
    return value


def asset(name):
    require(not re.search(r'[:\\\x00-\x1f\x7f-\x9f]', name) and
            all(p and not p.endswith(('.', ' ')) for p in name.split('/')), 'invalid relative asset path')
    return name


def add_move(layouts, screen, binding, style):
    fields(style, 'landscape portrait', 'move')
    require(style and screen['crc'] is not None, 'move needs a rectangle and complete --data with --base')
    address = screen['screen']
    places = binding['places']
    if address not in layouts:
        layouts[address] = dict(screen=address, elements=screen['elements'], places=places, crc=screen['crc'], moves=[])
    layout = layouts[address]
    require(layout['places'] == places, 'one screen cannot have different place sets')
    n = binding['element']
    require(all(m['element'] != n for m in layout['moves']), 'duplicate move')
    move = dict(screen['rectangles'][n], **style)
    for orientation in ('landscape', 'portrait'):
        rect = move[orientation]
        require(isinstance(rect, list) and len(rect) == 4, 'rectangle needs four coordinates')
        for v in rect:
            integer(v, -1024, 2047, orientation)
    layout['moves'].append(move)


def make_theme(index, recipe):
    fields(recipe, 'schema id name author styles background', 'recipe')
    integer(recipe['schema'], 1, 1, 'schema')
    ident = recipe['id']
    require(re.fullmatch(r'[A-Za-z0-9_-]{1,24}', ident) and
            not re.fullmatch(r'CON|AUX|NUL|PRN|COM\d|LPT\d', ident.upper()), 'invalid Installer id')
    require(re.fullmatch(r'[!-~][ -~]{0,38}', recipe['name']) and
            re.fullmatch(r'[ -~]{0,23}', recipe.get('author', '')), 'invalid Installer name or author')
    out = {k: recipe[k] for k in ('schema', 'id', 'name', 'author') if k in recipe}
    if 'background' in recipe:
        bg = recipe['background']
        fields(bg, 'file tab', 'background')
        out['background'] = dict(file=asset(bg['file']), tab=integer(bg['tab'], *index['ranges']['color'], 'tab'))
    screens = {s['screen']: s for s in index['screens']}
    layouts = {}
    seen = set()
    styles = recipe.get('styles', {})
    require(isinstance(styles, dict) and (styles or 'background' in out), 'expected named styles or background')
    for name, style in styles.items():
        c = index['controls'][name]
        kind = c['kind']
        if kind == 'element':
            add_move(layouts, screens[c['screen']], c, style)
            continue
        if kind == 'row':
            fields(style, 'zh en helpZh helpEn', name)
            key = (c['group'], c['page'], c['row'])
            require(1 <= key[0] <= 15 and 1 <= key[1] <= 65535 and 0 < key[2] < 0x7e40 and
                    not (key[0] == 2 and 0x7000 <= key[1] < 0x7080), f'{name}: unsupported row')
            require(key not in seen and style['zh'].strip() and style['en'].strip(), 'duplicate row or empty title')
            seen.add(key)
            for k, value in style.items():
                require(not re.search(r'[\x00-\x1f\x7f-\x9f]', value) and
                        len(value.encode('utf-16-le')) <= (60 if k.startswith('help') else 46), f'invalid {name}.{k}')
            out.setdefault('texts', []).append(dict(group=c['group'], page=c['page'], row=c['row'], **style))
            continue
        require(kind in index['ranges'], f'{name}: {kind} ID is not an element or slot')
        slot = c['slot']
        require((kind, slot) not in seen, f'{name}: duplicate slot')
        seen.add((kind, slot))
        if kind in ('color', 'gradient'):
            fields(style, 'rgba animation' if kind == 'color' else 'rgba', name)
            out.setdefault('colors', []).append(dict(slot=slot, rgba=color(style['rgba']), gradient=kind == 'gradient'))
            if 'animation' in style:
                a = style['animation']
                fields(a, 'from duration easing mode', 'animation')
                integer(a['duration'], 16, 3000, 'duration')
                color(a['from'])
                require(a['easing'] in ('linear', 'smooth') and a['mode'] in ('once', 'pulse'), 'invalid animation')
                out.setdefault('animations', []).append(dict(slot=slot, **a))
        else:
            fields(style, 'file', name)
            item = dict(slot=slot, file=asset(style['file']))
            if kind == 'icon':
                item['mask'] = c['mask']
                if 'icon' in index.get('slots', {}):
                    require(item['mask'] == index['slots']['icon'][slot]['mask'], f'{name}: icon mask mismatch')
            out.setdefault(kind + 's', []).append(item)
    require(len(out.get('texts', [])) <= 8 and len(out.get('animations', [])) <= 8, 'max 8 texts and 8 animations')
    if layouts:
        places = sum(len(l['places']) for l in layouts.values())
        size = 24 * len(layouts) + 4 * places + 36 * sum(len(l['moves']) for l in layouts.values())
        require(len(layouts) <= index['limits']['screens'] and places <= index['limits']['places'] and
                size <= 256 * 1024, 'layouts exceed Port or Installer limits')
        out['layouts'] = list(layouts.values())
    return out


def load(path):
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), 'duplicate JSON key')
        return obj
    obj = json.loads(path.read_text(encoding='utf-8-sig'), object_pairs_hook=unique)
    require(isinstance(obj, dict), 'expected JSON object')
    return obj


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--port', type=Path, required=True, help='Port source root')
    parser.add_argument('--data', type=Path, help='local resource slice, read only')
    parser.add_argument('--base', type=lambda s: int(s, 0), help='address of first byte of --data')
    parser.add_argument('--map', type=Path, help='user-confirmed control bindings JSON')
    action = parser.add_mutually_exclusive_group()
    action.add_argument('-q', '--query', help='symbol, label, kind, decimal or hex ID')
    action.add_argument('--theme', type=Path, help='named styles JSON to resolve')
    parser.add_argument('-o', '--output', type=Path, help='new UTF-8 JSON file (default stdout)')
    args = parser.parse_args()
    try:
        require((args.data is None) == (args.base is None), 'use --data and --base together')
        index = build_index(args.port)
        if args.map:
            add_bindings(index, load(args.map))
        if args.data:
            add_records(index, args.data, args.base)
        if args.theme:
            result = make_theme(index, load(args.theme))
        elif args.query:
            result = query(index, args.query)
        else:
            result = index
        payload = (json.dumps(result, ensure_ascii=False, indent=2) + '\n').encode('utf-8')
        if args.output:
            with args.output.open('xb') as f:
                f.write(payload)
        else:
            sys.stdout.buffer.write(payload)
    except (KeyError, OSError, ValueError, TypeError, AttributeError) as exc:
        parser.error(f'missing or unknown key {exc}' if isinstance(exc, KeyError) else str(exc))


if __name__ == '__main__':
    main()
