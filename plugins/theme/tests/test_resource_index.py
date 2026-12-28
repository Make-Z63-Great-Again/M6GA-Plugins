"""Offline tests. Set THEME_PORT to also exercise the live C2.01 source checkout."""
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path


TOOLS = Path(__file__).resolve().parents[1] / 'tools'
SPEC = importlib.util.spec_from_file_location('resource_index', TOOLS / 'resource_index.py')
ri = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ri)


class ResourceIndexTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.data = Path(self.tmp.name) / 'records'
        self.screen = dict(screen=320, elements=2, places=[800, 816], crc=None)
        self.index = dict(screens=[self.screen], recordBytes=68, rectanglesAt=24,
                          ranges=dict(color=[0, 560], gradient=[0, 47], icon=[0, 6625], font=[0, 23]),
                          limits=dict(screens=64, places=120, perScreen=32), controls={
                              'page': dict(kind='menu', group=2, page=10, screen=320, place=800),
                              'row': dict(kind='row', group=2, page=10, row=99),
                              'widget': dict(kind='widget', widget=1)})
        ri.add_bindings(self.index, {'label': dict(kind='element', menu='page', element=1)})

    def theme(self, **styles):
        return ri.make_theme(self.index, dict(schema=1, id='Test', name='Test', styles=styles))

    def test_c_tables_and_exact_query(self):
        table = 'theme_screen[THEME_SCREENS] = { {0x140u, 2u}, {440u, 7u}, };'
        self.assertEqual(ri.pairs(table, 'screen', 2), [(320, 2), (440, 7)])
        with self.assertRaises(ValueError):
            ri.pairs(table, 'screen', 1)
        with self.assertRaises(ValueError):
            ri.pairs(table.replace('2u', 'x + 2u'), 'screen', 2)
        self.assertEqual(ri.query(self.index, '0x320')['screens'], [self.screen])
        self.assertEqual(ri.query(self.index, '99')['controls']['row']['page'], 10)
        self.assertFalse(ri.query(self.index, '999')['controls'])

    def test_checked_palette_and_icon_metadata(self):
        icon = struct.pack('<II8xQ', 256, 33, 28)
        color = struct.pack('<I', 0x12345678)
        head = b'\x89PNG\r\n\x1a\n\0\0\0\rIHDR' + struct.pack('>IIBB7x', 42, 24, 8, 6)
        self.index['tables'] = {'icon': (0, zlib.crc32(icon)), 'color': (24, zlib.crc32(color))}
        self.index['ranges'] = {'icon': [0, 0], 'color': [0, 0]}
        self.data.write_bytes(icon + color + head)
        ri.add_records(self.index, self.data, 0)
        self.assertEqual(ri.query(self.index, 'icon:0')['value'],
                         dict(width=42, height=24, bitDepth=8, colorType=6, mask=True))
        self.assertEqual(ri.query(self.index, 'color:0')['value'], '#12345678')
        self.assertNotIn('slots', ri.query(self.index, 'page'))
        self.data.write_bytes(icon + bytes(4) + head)
        with self.assertRaisesRegex(ValueError, 'CRC mismatch'):
            ri.add_records(self.index, self.data, 0)

    def test_crc_includes_last_record_and_moves_keep_other_orientation(self):
        raw = bytearray(3 * 68)
        struct.pack_into('<8h', raw, 68 + 24, 1, 2, 3, 4, -2, 7, 98, 120)
        raw[-1] = 123
        self.data.write_bytes(b'prefix' + raw + b'tail')
        ri.add_records(self.index, self.data, 314)
        ri.add_bindings(self.index, {'area': dict(kind='element', screen=320, places=[800], element=0)})
        output = self.theme(label={'landscape': [-1024, 0, 100, 2047]}, area={'portrait': [0, 0, 10, 20]})
        self.assertEqual(output['layouts'], [dict(screen=320, elements=2, places=[800], crc=zlib.crc32(raw),
            moves=[dict(element=1, landscape=[-1024, 0, 100, 2047], portrait=[-2, 7, 98, 120]),
                   dict(element=0, landscape=[0, 0, 0, 0], portrait=[0, 0, 10, 20])])])
        ri.add_bindings(self.index, {'other': dict(kind='element', screen=320, places=[816], element=0)})
        move = dict(portrait=[0, 0, 10, 10])
        with self.assertRaisesRegex(ValueError, 'place sets'):
            self.theme(label=move, other=move)
        with self.assertRaises(ValueError):
            self.theme(label={'portrait': [0, 0, 10, 2048]})

    def test_missing_truncated_and_mismatched_records(self):
        with self.assertRaisesRegex(ValueError, 'complete'):
            self.theme(label={'landscape': [1, 2, 3, 4]})
        self.data.write_bytes(bytes(3 * 68 - 1))
        with self.assertRaisesRegex(ValueError, 'no complete'):
            ri.add_records(self.index, self.data, 320)
        self.screen['fnv'] = 1
        self.data.write_bytes(bytes(3 * 68))
        with self.assertRaisesRegex(ValueError, 'hash mismatch'):
            ri.add_records(self.index, self.data, 320)

    def test_never_guess_a_slot_or_rebind_a_port_symbol(self):
        for entry in [dict(kind='element', menu='page', element=2), dict(kind='icon', slot=100),
                      dict(kind='color', slot=True), dict(kind='gradient', slot=48),
                      dict(kind='element', screen=320, places=[801], element=0),
                      dict(kind='element', screen=320, places=[800, 800], element=0)]:
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                ri.add_bindings(self.index, {'bad': entry})
        with self.assertRaises(ValueError):
            ri.add_bindings(self.index, {'page': dict(kind='color', slot=1)})
        with self.assertRaises(ValueError):
            self.theme(widget={'landscape': [0, 0, 2, 2]})

    def test_style_limits_and_asset_references(self):
        ri.add_bindings(self.index, {'item': dict(kind='icon', slot=6625, mask=True),
                                     'stop': dict(kind='gradient', slot=47), 'font': dict(kind='font', slot=2)})
        result = self.theme(item={'file': 'icons/item.png'}, stop={'rgba': '#010203'}, font={'file': 'fonts/zh.hif'})
        self.assertEqual(result['icons'], [dict(file='icons/item.png', slot=6625, mask=True)])
        self.assertTrue(result['colors'][0]['gradient'])
        self.assertEqual(result['fonts'][0]['slot'], 2)
        for path in ('../a', 'folder//a', '/a', 'drive:a', 'a\\b'):
            with self.assertRaises(ValueError):
                self.theme(item={'file': path})
        with self.assertRaises(ValueError):
            self.theme(row={'zh': '文', 'en': 'a' * 24})
        animation = ri.load(TOOLS / 'carbon.json')['styles']['CarbonAccent']
        with self.assertRaises(ValueError):
            self.theme(stop=animation)
        ri.add_bindings(self.index, {str(i): dict(kind='color', slot=i) for i in range(9)})
        with self.assertRaisesRegex(ValueError, 'max 8'):
            self.theme(**{str(i): animation for i in range(9)})
        animation['animation']['duration'] = 15
        with self.assertRaises(ValueError):
            self.theme(**{'0': animation})
        self.data.write_text('{"id": "first", "id": "last"}', encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            ri.load(self.data)

    @unittest.skipUnless(os.getenv('THEME_PORT'), 'optional C2.01 Port source checkout')
    def test_real_port_examples_and_cli(self):
        port = Path(os.environ['THEME_PORT'])
        index = ri.build_index(port)
        self.assertEqual(len(index['screens']), 1649)
        self.assertEqual(len({p for s in index['screens'] for p in s['places']}), 1758)
        self.assertEqual(index['ranges'], self.index['ranges'])
        self.assertEqual(index['limits'], self.index['limits'])
        self.assertIn('Z63_VN_STOCK_PR_HQ', ri.query(index, 'ProRes HQ')['controls'])
        self.assertIn('Z63_PNP_AREA_ROW4_ID', ri.query(index, '16:9')['controls'])
        self.assertIn('menu_2_0119_31b6', ri.query(index, '0x31b6')['controls'])
        self.assertFalse(ri.query(index, '0x31b6')['screens'])
        self.assertFalse(ri.query(index, '0x7f70')['controls'])
        self.assertEqual(ri.query(index, '0x31b9')['screens'][0]['elements'], 9)
        self.assertEqual(index['controls']['Z63_VN_WIDGET_FILE_LABEL']['kind'], 'widget')
        cmd = [sys.executable, '-B', SPEC.origin, '--port', str(port), '--map', str(TOOLS / 'bindings.json'),
               '--theme', str(TOOLS / 'carbon.json'), '-o', str(self.data)]
        subprocess.run(cmd, check=True)
        project = ri.load(self.data)
        self.assertEqual(project['colors'][0]['slot'], project['animations'][0]['slot'])
        self.assertEqual([project['texts'][0][k] for k in ('group', 'page', 'row')], [2, 278, 12729])
        self.assertNotEqual(subprocess.run(cmd, capture_output=True).returncode, 0)
        self.assertEqual(ri.load(self.data), project)
        donor = ri.query(index, 'PHOTO_AF')['screens'][0]
        self.data.write_bytes(bytes((donor['elements'] + 1) * index['recordBytes']))
        ri.add_records(index, self.data, donor['screen'])
        title = ri.make_theme(index, ri.load(TOOLS / 'title.json'))
        self.assertEqual(title['layouts'][0]['moves'][0]['element'], 1)


if __name__ == '__main__':
    unittest.main()
