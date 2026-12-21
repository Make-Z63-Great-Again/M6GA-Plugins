#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later OR CC-BY-NC-SA-4.0 (the latter with the Fenestra commercial
# photography permission, EXCEPTIONS.md); see NOTICE.
"""Turn plugin.json (schema m6ga.plugin/v1) into the arguments of `fenestra.py module`.

usage: plugin_args.py PLUGIN_DIR [--gen-include DIR]... [--sdk SDK_DIR] [--field NAME]

Prints one argument per line: the entry file first, then the options. build.sh reads the lines and adds
only --output-dir. With --field it prints one manifest value (for example `id`) and nothing else.
plugin.json is the single place that names the entry, the sources, the include folders and the
capabilities; an unknown field, a path that leaves the plugin folder or a missing file stops the build.
"""
import json
import re
import sys
from pathlib import Path, PurePosixPath

SCHEMA = 'm6ga.plugin/v1'
REQUIRED = ('schema', 'id', 'version', 'kind', 'target', 'entry', 'required')
OPTIONAL = ('sources', 'includes', 'optional', 'feature_id', 'requires', 'provides', 'conflicts',
            'sdk_sources', 'simd', 'optimize', 'switch')
RESERVED = {'con', 'prn', 'aux', 'nul'} | {'com%d' % i for i in range(1, 10)} | {'lpt%d' % i for i in range(1, 10)}
KINDS = {'portable': ('portable',), 'native': ('z63-c201',)}


def fail(text):
    sys.stderr.write('plugin.json: %s\n' % text)
    sys.exit(1)


def inside(root, rel, what, must_be_file=True):
    if not isinstance(rel, str) or not rel:
        fail('%s: a path is expected' % what)
    p = PurePosixPath(rel)
    if '\\' in rel or p.is_absolute() or re.match(r'^[A-Za-z]:', rel) or '..' in p.parts:
        fail('%s: %r must be a path inside the plugin folder, written with /' % (what, rel))
    full = root / rel
    if must_be_file and not full.is_file():
        fail('%s: %s not found' % (what, rel))
    if not must_be_file and not full.is_dir():
        fail('%s: folder %s not found' % (what, rel))
    return full


def strings(m, key):
    v = m.get(key, [])
    if not isinstance(v, list) or any(not isinstance(x, str) or not x for x in v):
        fail('%s must be a list of strings' % key)
    return v


def mask(m, key, default=None):
    v = m.get(key, default)
    if not isinstance(v, str) or not re.fullmatch(r'0x[0-9a-fA-F]{1,16}', v):
        fail('%s must be a hexadecimal string such as "0x3f0000"' % key)
    return v


def main():
    argv = sys.argv[1:]
    if not argv:
        fail('usage: plugin_args.py PLUGIN_DIR [--gen-include DIR]... [--sdk SDK_DIR] [--field NAME]')
    root = Path(argv[0]).resolve()
    gen, sdk, field = [], None, None
    i = 1
    while i < len(argv):
        if argv[i] == '--gen-include' and i + 1 < len(argv):
            gen.append(Path(argv[i + 1]).resolve())
        elif argv[i] == '--sdk' and i + 1 < len(argv):
            sdk = Path(argv[i + 1]).resolve()
        elif argv[i] == '--field' and i + 1 < len(argv):
            field = argv[i + 1]
        else:
            fail('unknown argument %r' % argv[i])
        i += 2
    try:
        raw = (root / 'plugin.json').read_bytes()
    except OSError as e:
        fail(str(e))
    if raw.startswith(b'\xef\xbb\xbf'):
        fail('must be UTF-8 without a byte order mark')
    try:
        m = json.loads(raw.decode('utf-8'))
    except ValueError as e:
        fail(str(e))
    if not isinstance(m, dict):
        fail('an object is expected')
    for k in REQUIRED:
        if k not in m:
            fail('field %r is missing' % k)
    for k in m:
        if k not in REQUIRED and k not in OPTIONAL:
            fail('field %r is not part of %s' % (k, SCHEMA))
    if m['schema'] != SCHEMA:
        fail('schema %r, expected %r' % (m['schema'], SCHEMA))
    pid = m['id']
    if not isinstance(pid, str) or not re.fullmatch(r'[a-z0-9_-]{1,15}', pid) or pid in RESERVED:
        fail('id %r: 1 to 15 of a-z 0-9 _ -, and not a reserved Windows name' % (pid,))
    if not isinstance(m['version'], str) or not re.fullmatch(r'\d+\.\d+\.\d+(?:[-+][0-9A-Za-z.-]+)?', m['version']):
        fail('version %r is not a semantic version' % (m['version'],))
    if m['kind'] not in KINDS or m['target'] not in KINDS[m['kind']]:
        fail('kind %r with target %r is not supported here' % (m['kind'], m['target']))
    if field:
        v = m.get(field)
        if not isinstance(v, str):
            fail('field %r has no text value' % field)
        sys.stdout.buffer.write((v + '\n').encode('utf-8'))
        return
    entry = inside(root, m['entry'], 'entry')
    sources = strings(m, 'sources')
    if m['entry'] in sources or len(set(sources)) != len(sources):
        fail('sources: the entry is not repeated and no file is listed twice')
    out = [str(entry), '--id', pid, '--version', m['version']]
    out += ['--portable'] if m['kind'] == 'portable' else ['--native', '--target', m['target']]
    out += ['--required', mask(m, 'required'), '--optional', mask(m, 'optional', '0x0')]
    fid = m.get('feature_id', pid)
    if not isinstance(fid, str) or not fid:
        fail('feature_id must be text')
    out += ['--feature-id', fid]
    for rel in strings(m, 'includes'):
        out += ['--include-dir', str(inside(root, rel, 'includes', must_be_file=False))]
    for d in gen:
        out += ['--include-dir', str(d)]
    for rel in sources:
        out += ['--source', str(inside(root, rel, 'sources'))]
    sdk_sources = strings(m, 'sdk_sources')
    if sdk_sources and sdk is None:
        fail('sdk_sources needs --sdk SDK_DIR')
    for rel in sdk_sources:
        out += ['--source', str(inside(sdk, rel, 'sdk_sources'))]
    simd = m.get('simd', False)
    if not isinstance(simd, bool):
        fail('simd must be true or false')
    if simd:
        out.append('--simd')
    opt = m.get('optimize', '2')
    if opt not in ('2', 's', 'z'):
        fail('optimize must be "2", "s" or "z"')
    out += ['--optimize', opt]
    for key in ('requires', 'provides', 'conflicts'):
        for item in strings(m, key):
            out += ['--' + key, item]
    sw = m.get('switch')
    if sw is not None:
        if not isinstance(sw, dict) or set(sw) != {'id', 'name_zh', 'description', 'default', 'group'}:
            fail('switch needs exactly id, name_zh, description, default and group')
        if sw['default'] is not False:
            fail('switch.default must be false: new features start switched off')
    out.append('--emit-manifest')
    sys.stdout.buffer.write(('\n'.join(out) + '\n').encode('utf-8'))


if __name__ == '__main__':
    main()
