# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import ctypes as ct
import os
import json
import pathlib
import subprocess
import tempfile
import unittest
from wire import (Camera, Host, STILL, STOCK, HOLD, OFF, VIDEO, PHOTO,
                  CALL, OPEN, CAMERA, GUIDE, VR_KEY, SHIFT_KEY, wire_event,
                  OK, IO, STALE, STUCK, INTERRUPTED, OWNER, SHUTTER_KEY, SWITCH, PHOTO_REQ, PRECAP)

ROOT = pathlib.Path(__file__).resolve().parents[1]
SDK = pathlib.Path(os.environ.get('FENESTRA_SDK_DIR', ROOT.parents[2] / 'M6GA-Fenestra'))
CC = os.environ.get('CC', 'cc')

def compile_test(args, sdk=False):
    flags = [CC, '-std=c11','-Wall','-Wextra','-Werror','-O2','-Iinclude']
    if sdk:
        flags += ['-I', str(SDK/'include')]
    subprocess.run(flags + args, cwd=ROOT, check=True)

class Policies(unittest.TestCase):
    def test_independent_opt_in(self):
        plugin = json.loads((ROOT / "plugin.json").read_text(encoding="utf-8"))
        self.assertEqual(plugin["id"], "vr_opt")
        self.assertIs(plugin["switch"]["default"], False)
        self.assertEqual(int(plugin["required"], 0), 0x210000)
        self.assertEqual(int(plugin["optional"], 0), 0)
        self.assertEqual(set(plugin["requires"]), {
            "service:z63.menu", "service:camera.events", "service:camera.stabilizer.guide"})
        self.assertEqual(plugin["conflicts"], ["org.m6ga.guide"])
        self.assertEqual(plugin["assets"], [])

    def test_sdk_wire_layout(self):
        platform = SDK / "src/platform/z63_c201"
        if not platform.is_dir():
            self.skipTest("full Fenestra source tree not supplied")
        for rel in ("services/camera_events/port_camera_events.h",
                    "module_services/port_abi/port_stabilizer_guide.h"):
            expected = platform / rel
            self.assertEqual((ROOT / "include" / expected.name).read_bytes(), expected.read_bytes())

    def test_policy_and_exposure_timing(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = str(pathlib.Path(tmp) / 'test')
            for name in ('policy', 'sequence'):
                compile_test(['src/vr_policy.c', 'tests/'+name+'_test.c', '-o', exe])
                subprocess.run([exe], check=True)

@unittest.skipUnless((SDK/'include'/'fenestra_sdk.h').is_file(), 'FENESTRA_SDK_DIR not set')
class Worker(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        out = str(pathlib.Path(tmp.name) / 'worker.so')
        compile_test(['-fPIC', '-shared', *sorted(str(x) for x in ROOT.glob('src/*.c')), '-o', out], True)
        cls.lib = ct.CDLL(out)
        cls.gen = 0

    def camera(self):
        type(self).gen += 1
        return Camera(Host(self.lib), self.gen)

    def test_arm_once_and_stop(self):
        cam = self.camera().run(260)
        self.assertEqual(cam.levels(), [])
        cam.run(2400)
        self.assertEqual(cam.levels(), [STOCK, STILL])
        self.assertEqual(cam.active, STILL)
        self.assertEqual(len(cam.rows), 1)
        self.assertIn('慢门', cam.labels[-1])
        self.assertIn(VR_KEY, cam.keys)
        self.assertLess(cam.seq, 200)
        self.assertLessEqual(cam.stop(), 12)
        self.assertEqual(cam.levels()[-1], 0)

    def test_gate(self):
        for attr, v in [('view', VIDEO), ('view', 0), ('setting', 0), ('setting', 2),
                        ('setting', 3), ('shift', 1), ('shift', 2), ('shift', 7), ('phase', 2), ('media', 1), ('media', 2),
                        ('firmware', b'C 2.00'), ('model', b'Nikon Z8'), ('bindings', 146)]:
            with self.subTest(attr=attr, v=v):
                cam = self.camera()
                setattr(cam, attr, v)
                cam.run(2500)
                self.assertNotIn(GUIDE, cam.opens)
                self.assertEqual(cam.levels(), [])

    def test_wrong_or_missing_status_never_reads_active(self):
        for mode in ('partial','missing','keeper','read','silent','lost_reply','stuck','late'):
            with self.subTest(mode=mode):
                cam = self.camera()
                counter = [0]
                def change(x, op, data):
                    if op == (CALL, GUIDE, 4) and mode == 'read':
                        return OK, [2816], bytes(703)
                    if op != (CALL, GUIDE, 0):
                        return
                    result, values, payload = x.service(0, data)
                    if mode == 'late' and x.target:
                        x.status = 1
                        x.pending = 100
                        return OK, [], bytes([1]) + payload[1:]
                    if x.active == STILL:
                        counter[0] += 1
                        if mode == 'missing':
                            return OK, [], payload[:44]
                        if mode == 'keeper' and counter[0] < 3:
                            return result, values, payload
                        if mode == 'silent':
                            return IO, [], b''
                        if mode == 'stuck':
                            x.status = STUCK
                        if mode == 'lost_reply':
                            return STALE, [], b''
                        return OK, [], payload[:8] + HOLD.to_bytes(4,'little') + (6).to_bytes(4,'little') + payload[16:]
                    if mode == 'stuck' and counter[0]:
                        return OK, [], (3).to_bytes(4,'little') + payload[4:]
                    return result, values, payload
                cam.override = change
                cam.run(15500)
                self.assertNotIn(GUIDE, cam.handles.values())
                self.assertEqual(cam.active, 0)
                self.assertLessEqual(cam.levels().count(STILL), 1)
                if mode != 'keeper':
                    self.assertNotIn('慢门保持', cam.labels)
                if mode in ('read','late'):
                    self.assertNotIn(STILL, cam.levels())

    def test_drop_and_resume(self):
        for attr, bad, good in [('view', VIDEO, PHOTO), ('setting', 0, 1),
                                ('setting', 2, 1), ('shift', 1, 0), ('shift', 2, 0), ('media', 1, 0), ('phase', 3, 0)]:
            with self.subTest(attr=attr, bad=bad):
                cam = self.camera().run()
                setattr(cam, attr, bad)
                cam.run(280)
                self.assertEqual(cam.levels(), [STOCK, STILL, 0])
                self.assertNotIn(GUIDE, cam.handles.values())
                setattr(cam, attr, good)
                cam.run(2000)
                self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL])

    def test_view_loss(self):
        cam = self.camera().run()
        cam.view = 0
        cam.run(500)
        self.assertIn('最近', cam.labels[-1])
        self.assertEqual(cam.levels(), [STOCK, STILL])
        cam.view = PHOTO
        cam.run(500)
        self.assertEqual(cam.levels(), [STOCK, STILL])
        cam.view = 0
        cam.run(2200)
        self.assertNotIn(GUIDE, cam.handles.values())
        self.assertIn('最近', cam.labels[-1])

    def test_busy_is_bounded(self):
        cam = self.camera()
        cam.busy[(OPEN, GUIDE, 0)] = 100
        cam.run(20000)
        self.assertEqual(cam.levels(), [])
        self.assertIn('占用', cam.labels[-1])
        self.assertEqual(cam.busy[(OPEN, GUIDE, 0)], 97)
        for op in ((CALL, GUIDE, 0), (CALL, GUIDE, 2), (CALL, CAMERA, 0), (CALL, CAMERA, 2)):
            with self.subTest(op=op):
                cam = self.camera().run()
                cam.busy[op] = 1000
                cam.run(4000)
                self.assertNotIn(GUIDE, cam.handles.values())
                self.assertLessEqual(1000-cam.busy[op], 10)

    def test_profile_after_shot(self):
        cam = self.camera().run(2500)
        cam.pages.append(([wire_event(cam.ms, us=8000)],0))
        cam.run(700)
        cam.pages.append(([wire_event(cam.ms, us=8000)],0))
        cam.run(320)
        self.assertEqual(cam.levels(), [STOCK, STILL])
        cam.run(1000)
        self.assertEqual(cam.levels(), [STOCK, STILL, HOLD])
        cam.pages.append(([wire_event(cam.ms, us=5000000), wire_event(cam.ms+1, kind=3)],0))
        cam.view = 0
        cam.run(5000)
        self.assertEqual(cam.levels(), [STOCK, STILL, HOLD])
        cam.pages.append(([wire_event(cam.ms,kind=4)],0))
        cam.view = PHOTO
        cam.run(300)
        self.assertEqual(cam.levels(), [STOCK, STILL, HOLD])
        cam.run(500)
        self.assertEqual(cam.levels(), [STOCK, STILL, HOLD, STILL])

    def test_pan_and_loss(self):
        cam = self.camera().run(2500)
        for i in range(0,18,2):
            # NEXT drains all queued events in one request.
            cam.pages.append(([wire_event(cam.ms-40+j*40,kind=2,motion=9,position=(i+j)*16)
                               for j in range(2)],0))
            cam.run(80)
        self.assertEqual(cam.levels(), [STOCK, STILL, STOCK])
        cam.run(5500)
        self.assertEqual(cam.active, STILL)
        cam.pages.append(([wire_event(cam.ms,kind=2)],2))
        cam.run(1800)
        self.assertEqual(cam.active, STOCK)
        cam.run(4400)
        self.assertEqual(cam.active, STILL)

    def test_stop_with_every_request_pending(self):
        observed = set()
        for steps in range(1, 36):
            cam = self.camera()
            count = 0
            while count < steps:
                if cam.step():
                    count += 1
                else:
                    cam.ms += 20
                self.assertLess(cam.ms, 5000)
            observed.add(cam.actions[-1][1:])
            self.assertLessEqual(cam.stop(), 10)
            if STILL in cam.levels():
                self.assertEqual(cam.requests[-1][1:], (CALL, GUIDE, 1, bytes(8)))
                self.assertEqual(cam.status, OFF)
        self.assertTrue({(CALL, GUIDE, i) for i in (0,1,2,4)}.issubset(observed))

    def test_pixel_shift_preflight_and_unknown(self):
        for value in (1,2,3,0xffffffff):
            cam = self.camera()
            cam.shift = value
            cam.run(1000)
            self.assertIn(SHIFT_KEY, cam.keys)
            self.assertIn('位移', cam.labels[-1])
            self.assertNotIn(GUIDE, cam.opens)
            self.assertFalse(cam.configs)
        cam = self.camera().run()
        def short(x,op,data):
            if op == (CALL,CAMERA,2) and data == SHIFT_KEY.to_bytes(4,'little'):
                return OK, [], b''
        cam.override = short
        cam.run(500)
        self.assertEqual(cam.levels()[-1],0)
        self.assertNotIn(GUIDE, cam.handles.values())

    def test_camera_ready_after_worker(self):
        cam = self.camera()
        def cold(x, op, data):
            if op == (OPEN,CAMERA,0) and x.ms < 2750:
                return INTERRUPTED, [], b''
        cam.override = cold
        cam.run(1700)
        self.assertFalse(cam.configs)
        cam.run(1600)
        self.assertEqual(cam.levels(),[STOCK,STILL])

    def test_stale_view_cannot_hold(self):
        cam = self.camera().run()
        for i in range(16):
            cam.step()
            cam.ms += 100
        self.assertNotIn(GUIDE,cam.handles.values())
        self.assertEqual(cam.levels()[-1],0)

    def test_inconsistent_shift_and_sport(self):
        for what in ('sport','shift','steady','kept'):
            cam = self.camera().run()
            if what=='sport':
                cam.sport=1
            else:
                cam.pages.append(([wire_event(cam.ms,kind=2,flags={'shift':1,'steady':2,'kept':4}[what])],0))
            cam.run(7000)
            self.assertEqual(cam.levels(),[STOCK,STILL,0], what)
            self.assertNotIn(GUIDE,cam.handles.values())

    def test_keeper_failure(self):
        cam=self.camera().run()
        cam.failed=1
        cam.run(350)
        self.assertIn('检查',cam.labels[-1])
        cam.view=0
        cam.run(300)
        self.assertNotIn('慢门',cam.labels[-1])
        cam.view=PHOTO
        cam.held=1
        cam.run(500)
        self.assertIn('慢门',cam.labels[-1])
        cam.active=STOCK
        cam.reason=5
        cam.run(800)
        self.assertEqual(cam.levels(),[STOCK,STILL,0])

    def test_long_page_queue(self):
        cam=self.camera().run()
        t=cam.ms
        # Simulate a late worker. A full page is not permission to change
        # profiles until the subsequent page has been inspected.
        for page in range(5):
            cam.pages.append(([wire_event(t-1400+(23*page+i)*10,kind=2,motion=10,position=(page*23+i)*8)
                                for i in range(23)],0))
        last=[0]
        def watch(x,op,data):
            if op==(CALL,GUIDE,1) and data[:4] == STOCK.to_bytes(4,'little'):
                last[0]=len(x.pages)
        cam.override=watch
        cam.run(300)
        self.assertEqual(last[0],0)
        self.assertEqual(cam.levels(),[STOCK,STILL,STOCK])

    def test_clock_restart_requires_fresh_photo(self):
        cam = self.camera().run(5000)
        cam.ms = 40
        cam.run(260)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0])
        self.assertNotIn(GUIDE, cam.handles.values())
        cam.run(1800)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL])
        cam.ms = 20
        cam.setting = 2
        cam.run(2000)
        self.assertEqual(cam.levels()[-1], 0)
        self.assertNotIn(GUIDE, cam.handles.values())

    def test_missing_show_does_not_pin_profile(self):
        for lost in (0, 2):
            cam = self.camera().run(2500)
            cam.pages.append(([wire_event(cam.ms, us=5000000), wire_event(cam.ms+1, kind=3)], 0))
            cam.view = 0
            cam.run(800)
            cam.pages.append(([], lost))
            cam.run(4400)
            self.assertEqual(cam.levels(), [STOCK, STILL])
            cam.run(2600)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0])
            self.assertNotIn(GUIDE, cam.handles.values())

    def test_no_shot_blackout_and_repeated_blank(self):
        cam = self.camera().run(2500)
        cam.view = 0
        for _ in range(12):
            cam.pages.append(([wire_event(cam.ms, kind=3)], 0))
            cam.run(300)
        self.assertNotIn(GUIDE, cam.handles.values())
        self.assertEqual(cam.levels(), [STOCK, STILL, 0])

    def test_short_exposures_need_a_consecutive_pair(self):
        cam = self.camera().run(2500)
        for length in (8000, 32000, 8000):
            cam.pages.append(([wire_event(cam.ms, us=length)], 0))
            cam.run(3200)
        self.assertEqual(cam.levels(), [STOCK, STILL])
        cam.pages.append(([wire_event(cam.ms, us=8000)], 0))
        cam.run(900)
        self.assertEqual(cam.levels(), [STOCK, STILL, HOLD])

    def test_shift_event_confirmed_by_camera_can_resume(self):
        for skew in range(0, 120, 20):
            cam = self.camera().run(2500 + skew)
            cam.shift = 1
            cam.pages.append(([wire_event(cam.ms, kind=2, flags=1)], 0))
            cam.run(500)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0])
            # The real Port drops old notifications on a new ENABLE.
            cam.pages.clear()
            cam.shift = 0
            cam.run(2000)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL], skew)

    def test_shift_during_service_change(self):
        cam = self.camera()
        def delay(x, op, data):
            if op == (CALL, GUIDE, 1) and data[0] == STILL:
                x.pending = 15
        cam.override = delay
        cam.run(780)
        cam.shift = 1
        cam.run(1100)
        self.assertNotIn(GUIDE, cam.handles.values())
        self.assertEqual(cam.levels(), [STOCK, STILL, 0])
        self.assertNotIn('未确认', ''.join(cam.labels))

    def test_active_exposure_extends_restore_limit(self):
        cam = self.camera().run(2500)
        cam.pages.append(([wire_event(cam.ms, us=15000000), wire_event(cam.ms + 1, kind=3)], 0))
        cam.run(400)
        cam.media = 8
        cam.pending = 380
        cam.run(13000)
        self.assertIn(GUIDE, cam.handles.values())
        self.assertNotIn('未确认', ''.join(cam.labels))
        cam.run(1600)
        cam.pages.append(([wire_event(cam.ms, kind=4)], 0))
        cam.run(1600)
        self.assertNotIn(GUIDE, cam.handles.values())
        cam.media = 0
        cam.run(1600)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL])

    def test_wraparound_is_not_a_pan(self):
        for skew in range(6):
            cam = self.camera().run(2500)
            for i in range(24):
                k = (i + skew) % 6
                report = wire_event(cam.ms, kind=2, motion=8 if k else -40, position=8*k)
                cam.pages.append(([report], 0))
                cam.run(40)
            self.assertEqual(cam.levels(), [STOCK, STILL], skew)

    def test_invalid_baseline_blocks_profile(self):
        for fill in (0, 255):
            cam = self.camera()
            def read_bad(x, op, data):
                if op == (CALL, GUIDE, 4):
                    return OK, [2816], bytes([fill]) * 704
            cam.override = read_bad
            cam.run(3500)
            self.assertEqual(cam.levels(), [STOCK, 0])
            self.assertEqual(cam.labels[-1], '参数不匹配')
            self.assertNotIn(GUIDE, cam.handles.values())

    def test_unexpected_event_stops_once(self):
        for event in (wire_event(2750, kind=5), wire_event(2750, kind=2, flags=8),
                      wire_event(2750, kind=2, us=3)):
            cam = self.camera().run()
            cam.pages.append(([event], 0))
            cam.run(3000)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0])
            self.assertIn('异常', cam.labels[-1])
            self.assertNotIn(GUIDE, cam.handles.values())

    def test_camera_interruption_requires_new_preflight(self):
        for key in (None, VR_KEY, SHIFT_KEY):
            cam = self.camera().run()
            def sleeping(x, op, data):
                if key is None and op == (CALL, CAMERA, 0):
                    return INTERRUPTED, [], b''
                if key and op == (CALL, CAMERA, 2) and data == key.to_bytes(4, 'little'):
                    return INTERRUPTED, [], b''
            cam.override = sleeping
            cam.run(500)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0])
            self.assertNotIn(GUIDE, cam.handles.values())
            cam.override = None
            cam.run(260)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0])
            cam.run(1500)
            self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL], key)

    def test_shutter_half_and_full_guard_changes(self):
        for level in (1, 2):
            cam = self.camera().run(180)
            cam.signal(SHUTTER_KEY, level)
            cam.run(2300)
            self.assertFalse(cam.configs)
            cam.signal(SHUTTER_KEY, 0, level)
            cam.run(300)
            self.assertFalse(cam.configs)
            cam.run(2000)
            self.assertEqual(cam.levels(), [STOCK, STILL])
            cam.pages.append(([wire_event(cam.ms, us=8000)], 0))
            cam.run(700)
            cam.signal(SHUTTER_KEY, level)
            cam.pages.append(([wire_event(cam.ms, us=8000)], 0))
            cam.run(1200)
            self.assertEqual(cam.levels(), [STOCK, STILL])
            cam.signal(SHUTTER_KEY, 0, level)
            cam.run(1200)
            self.assertEqual(cam.levels(), [STOCK, STILL, HOLD])

    def test_photo_request_and_overflow_delay_activation(self):
        for event in (PHOTO_REQ, PRECAP, None):
            cam = self.camera().run(200)
            if event:
                cam.signal(event, 1)
            else:
                for _ in range(68):
                    cam.signal(8, 1)
            cam.run(550)
            self.assertFalse(cam.configs)
            cam.run(2300)
            self.assertEqual(cam.levels(), [STOCK, STILL])

    def test_switch_off_beats_worker_stop(self):
        cam = self.camera().run(2400)
        cam.signal(SWITCH, OWNER + 1, 0)
        cam.run(300)
        self.assertEqual(cam.levels(), [STOCK, STILL])
        cam.signal(SWITCH, OWNER, 0)
        cam.run(220)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0])
        self.assertNotIn(GUIDE, cam.handles.values())
        cam.run(1100)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0])
        cam.signal(SWITCH, OWNER, 1)
        cam.run(1700)
        self.assertEqual(cam.levels(), [STOCK, STILL, 0, STOCK, STILL])

    def test_lens_traffic_cannot_mask_shutter_or_starve_activation(self):
        # Port worker_pace schedules the next entry one period after EMPTY.
        # A shared SNAPSHOT cursor would skip events published in that gap.
        cam = self.camera()
        for k in range(220):
            if k == 3:
                cam.signal(SHUTTER_KEY, 1)
            if k == 70:
                cam.signal(SHUTTER_KEY, 0, 1)
            cam.signal(24, 1)
            for _ in range(30):
                if not cam.step() or cam.reply[4:8] != bytes(4):
                    break
            if 10 < k < 70:
                self.assertFalse(cam.configs)
            cam.ms += 20
        self.assertEqual(cam.levels(), [STOCK, STILL])
        self.assertGreaterEqual(cam.configs[0][0], 1000+70*20+500)
