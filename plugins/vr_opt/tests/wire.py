# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Portable services ABI v1. Fake camera, exact wire messages, no hardware."""
import ctypes as ct
import struct

OK, ARG, STATE, CAP, BUDGET, BUSY, STALE, TIMEOUT, IO, BOUNDS, INTEGRITY, CLOSE, EMPTY, INTERRUPTED = range(14)
PLATFORM, EVENT = 22, 3
OPEN, RELEASE, CALL, INFO = 1, 2, 3, 6
MENU, CAMERA, GUIDE = b'z63.menu', b'camera.events', b'camera.stabilizer.guide'
OFF, CHANGING, ON, STUCK = range(4)
STOCK, HOLD, STILL = 9, 25, 57
PHOTO, VIDEO = 1, 2
SWITCH, SHUTTER_KEY, PHOTO_REQ, PRECAP = 14, 18, 19, 20
REPLY = 816
OWNER, GENERATION, CAPABILITIES = 3, 7, 0x210000
VR_KEY, SHIFT_KEY = 0x0700056e, 0x06000600

def wire_event(t_ms, kind=1, us=0, flags=0, motion=0, position=0):
    return struct.pack('<QHHI6hI', t_ms * 24000, kind, flags, us,
                       motion, 0, 0, position, 0, 0, 0)

def api_bytes(now, address, event=2, gen=GENERATION, caps=CAPABILITIES):
    return struct.pack('<IIQQ4IQQII', 1, 64, 0, 0, 1, OWNER, gen, caps, now, address, event, 0)

def utf16(data):
    return data.decode('utf-16le').split('\x00')[0]

class Host:
    def __init__(self, lib):
        self.lib = lib
        self.mem = ct.create_string_buffer(2 * REPLY)
        self.req = lib.fenestra_module_entry
        self.req.argtypes = [ct.c_void_p]
        self.req.restype = ct.c_int

    def invoke(self, now, event, gen, reply):
        if reply is not None:
            self.mem[REPLY:] = reply
        rc = self.req(api_bytes(now, ct.addressof(self.mem), event, gen))
        assert rc == 0, rc
        return self.mem[:REPLY]

class Camera:
    """Simulate the worker. A repeated sequence returns the last reply."""
    def __init__(self, worker, gen=GENERATION):
        self.worker, self.gen = worker, gen
        self.seq, self.ms = 0, 1000
        self.last_req = None
        self.reply = bytes(REPLY)
        self.view, self.phase, self.media = PHOTO, 0, 0
        self.setting, self.shift = 1, 0
        self.model, self.firmware, self.bindings = b'Nikon Z6III', b'C 2.01', 25
        self.status, self.target, self.active, self.reason = OFF, 0, 0, 0
        self.actions, self.configs, self.labels, self.pages = [], [], [], []
        self.rows, self.handles = [], {}
        self.finished, self.pending, self.opens = False, 0, []
        self.wanted, self.busy, self.keys = None, {}, []
        self.override = None
        self.stop_queue = 8
        self.requests = []
        self.signals = []
        self.head = self.key_token = 0
        self.held = self.failed = self.lost = self.repaired = self.sport = 0

    def step(self, stop=False, clear=False):
        raw = self.worker.invoke(self.ms, 5 if stop else 2, self.gen,
                                 bytes(REPLY) if clear else self.reply)
        seq, fn, gen, n, a, b, c, d = struct.unpack_from('<4I4Q', raw)
        if seq == self.seq:
            assert seq == 0 or self.last_req == raw
            return False
        assert (seq, gen, d) == (self.seq+1, self.gen, 0) and n <= 768, (seq, gen, n, d)
        self.last_req, self.seq = raw, seq
        data = raw[48:48+n]
        if fn == EVENT:
            assert stop and not n
            if self.stop_queue:
                self.stop_queue -= 1
                reply = OK, [5], b''
            else:
                self.finished = True
                reply = EMPTY, [], b''
        else:
            assert fn == PLATFORM
            name = data.rstrip(b'\0') if a == OPEN else self.handles.get(b)
            self.actions.append((self.ms, a, name, c))
            self.requests.append((self.ms, a, name, c, data))
            op = (a, name, c)
            reply = self.override(self, op, data) if self.override else None
            if reply is None and self.busy.get(op, 0):
                self.busy[op] -= 1
                reply = BUSY, [], b''
            if reply is None:
                reply = self.dispatch(a, b, c, data)
        result, values, payload = reply
        self.reply = (struct.pack('<4I4Q', seq, result, len(payload), 0,
                                  *(values + [0]*(4-len(values)))) + payload).ljust(REPLY, b'\0')
        return True

    def signal(self, kind, key, value=0):
        self.head += 1
        self.signals.append(struct.pack('<Q4I', self.head, kind, 0, key, value))

    def dispatch(self, a, b, c, data):
        if a == INFO:
            assert not b and not c and not data
            return OK, [], struct.pack('<8I32x48s32s', 1, 144, self.bindings,
                                       CAPABILITIES, 0, 0, OWNER, self.gen, self.model, self.firmware)
        if a == OPEN:
            name = data.rstrip(b'\0')
            assert name in (MENU, CAMERA, GUIDE) and b == 1 and len(data) == 64
            self.opens.append(name)
            token = (OWNER<<48) | (self.gen<<16) | len(self.opens)
            if c:
                assert c == 1 and name == CAMERA and CAMERA in self.handles.values() and not self.key_token
                self.key_token = token
            else:
                assert name not in self.handles.values()
            self.handles[token] = name
            return OK, [token, 4, 4, 8], b''
        if a == RELEASE:
            assert not c and not data
            if self.handles.pop(b) == GUIDE:
                self.active, self.target, self.status, self.reason = 0, 0, OFF, 0
            return OK, [], b''
        assert a == CALL
        name = self.handles[b]
        if name == MENU:
            if c == 512:
                assert len(data) == 488
                assert struct.unpack_from('<II', data) == (488, 2)
                assert struct.unpack_from('<2I', data, 40) == (18, 4)
                assert struct.unpack_from('<5I', data, 468) == (1, 0, 1, 1, 0)
                assert 0 < len(utf16(data[148:244])) <= 30
                assert 0 < len(utf16(data[244:340])) <= 30
                self.rows.append(data)
                self.labels.append(utf16(data[340:372]))
                return OK, [37], b''
            assert c == 513 and len(data) == 148
            assert struct.unpack_from('<5I', data) == (37, 0, 1, 1, 0)
            label = utf16(data[20:52])
            assert 0 < len(label) <= 15
            self.labels.append(label)
            return OK, [], b''
        if name == CAMERA:
            if c == 0:
                assert not data
                if b == self.key_token:
                    self.signals.clear()
                return OK, [], struct.pack('<Q6I', self.head, 0, self.phase, self.media, 64, self.view, 0)
            if c == 1:
                assert b == self.key_token and not data
                if len(self.signals) > 64:
                    return STALE, [], b''
                if not self.signals:
                    return EMPTY, [], b''
                return OK, [], self.signals.pop(0)
            assert c == 2 and len(data) == 4
            key, = struct.unpack('<I', data)
            self.keys.append(key)
            assert key in (VR_KEY,SHIFT_KEY), hex(key)
            return OK, [], struct.pack('<I', self.setting if key==VR_KEY else self.shift)
        return self.service(c, data)

    def service(self, c, data):
        if c == 0:
            assert not data
            if self.status == CHANGING:
                if self.pending:
                    self.pending -= 1
                else:
                    self.active = self.target
                    self.status = ON if self.active else OFF
                    self.reason = 0
            vals = [self.status, self.target, self.active, self.reason, 0,
                    24000000, 1024, 682, 2816, 0, 0, 0, 0, self.sport, 0, 0, 0, 0, 0,
                    self.held, self.held, self.lost, self.repaired, self.failed, 0, 0, 0, 0]
            return OK, [], struct.pack('<28I', *vals)
        if c == 1:
            level, reserved = struct.unpack('<II', data)
            assert not reserved and level in (0, STOCK, HOLD, STILL)
            if self.status == CHANGING:
                return BUSY, [], b''
            assert level <= STOCK or self.active in (STOCK, HOLD, STILL)
            self.configs.append((self.ms, level))
            self.target, self.status = level, CHANGING
            return OK, [], b''
        if c == 2:
            assert data == bytes(8) and self.active
            page, lost = self.pages.pop(0) if self.pages else ([], 0)
            return OK, [], (struct.pack('<4I', len(page), lost, 0, 0) + b''.join(page)).ljust(752,b'\0')
        if c == 4:
            area, offset, n, reserved = struct.unpack('<4I',data)
            assert area == reserved == 0 and offset + n <= 2816 and 0 < n <= 704
            return OK, [2816], bytes([7])*n
        raise AssertionError(c)

    def run(self, length=2000):
        until = self.ms + length
        while self.ms < until:
            for _ in range(32):
                if not self.step():
                    break
            else:
                raise AssertionError('unbounded worker loop')
            self.ms += 20
        return self

    def stop(self):
        for i in range(16):
            self.step(True, i == 0)
            if self.finished:
                # The real worker calls fx_service_stop after the drain. This
                # models DETACH, including the CONFIGURE-in-flight case.
                for token in list(self.handles):
                    self.dispatch(RELEASE,token,0,b'')
                return i+1
            self.ms += 2
        raise AssertionError('worker STOP budget exceeded')

    def levels(self):
        return [level for _, level in self.configs]
