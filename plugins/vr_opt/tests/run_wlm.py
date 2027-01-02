# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Replay the black-box SDK tests on the compiled ARM64 WLM with Unicorn 2."""
import hashlib
import json
import pathlib
import struct
import sys
import unittest

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_PROT_READ, UC_PROT_WRITE
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0
from test_plugin import ROOT, SDK, Worker
from wire import Camera, REPLY, api_bytes, CAPABILITIES

sys.path.insert(0, str(SDK))
from host.module_header import PORTABLE_IDENTITY, validate_package

class Arm:
    BASE, API, IPC, STACK, END = 0x10000000, 0x20000000, 0x20002000, 0x30000000, 0x40000000

    def __init__(self, package):
        self.uc = u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        data = package.read_bytes()
        m = json.loads(package.with_suffix('.manifest.json').read_text(encoding='utf-8'))
        assert m['package_id'] == 'vr_opt' and m['sha256'] == hashlib.sha256(data).hexdigest()
        meta = validate_package(data, PORTABLE_IDENTITY, capabilities=CAPABILITIES)
        assert meta['entry_abi'] == 1 and meta['required'] == CAPABILITIES
        assert data[24:56] == PORTABLE_IDENTITY and not meta['optional']
        at = meta['header_bytes']
        pages = {}
        for _ in range(meta['segments']):
            offset, pos, size, mem, perm, align = struct.unpack_from('<6I', data, at)
            assert 0 < perm <= 5 and perm != 4
            at += 24
            for page in range(offset // 4096, (offset + mem + 4095) // 4096):
                if page in pages:
                    assert pages[page] == perm
                    continue
                pages[page] = perm
                u.mem_map(self.BASE + 4096*page, 4096, perm)
            if size:
                u.mem_write(self.BASE + offset, data[pos:pos+size])
        for _ in range(meta['relocations']):
            offset, kind, value = struct.unpack_from('<IIQ', data, at)
            assert kind == 1
            u.mem_write(self.BASE + offset, struct.pack('<Q', self.BASE + value))
            at += 16
        self.entry = self.BASE + meta['entry_offset']
        self.stack = meta['user_stack_bytes']
        u.mem_map(self.API, 4096, UC_PROT_READ)
        u.mem_map(self.IPC, 4096, UC_PROT_READ | UC_PROT_WRITE)
        u.mem_map(self.STACK, self.stack, UC_PROT_READ | UC_PROT_WRITE)
        u.mem_write(self.STACK, b'\xa5' * self.stack)
        self.calls = 0

    def stack_mark(self):
        data = bytes(self.uc.mem_read(self.STACK, self.stack))
        return len(data.lstrip(b'\xa5'))

    def invoke(self, now, event, gen, reply):
        u = self.uc
        u.mem_write(self.API, api_bytes(now, self.IPC, event, gen))
        u.mem_write(self.IPC + REPLY, reply)
        sp = self.STACK + self.stack
        u.reg_write(UC_ARM64_REG_SP, sp)
        u.reg_write(UC_ARM64_REG_LR, self.END)
        u.reg_write(UC_ARM64_REG_X0, self.API)
        u.emu_start(self.entry, self.END, count=200000)
        assert u.reg_read(UC_ARM64_REG_PC) == self.END
        assert u.reg_read(UC_ARM64_REG_SP) == sp
        assert u.reg_read(UC_ARM64_REG_X0) == 0
        assert bytes(u.mem_read(self.IPC + REPLY, REPLY)) == reply
        self.calls += 1
        return bytes(u.mem_read(self.IPC, REPLY))

class Compiled(Worker):
    @classmethod
    def setUpClass(cls):
        cls.gen = 0
        cls.worker = Arm(ROOT.parents[1] / 'build/vr_opt/vr_opt.wlm')

    def camera(self):
        type(self).gen += 1
        return Camera(self.worker, self.gen)

    @classmethod
    def tearDownClass(cls):
        print('ARM64 invocations',cls.worker.calls,'stack watermark',cls.worker.stack_mark(),'of',cls.worker.stack)
        assert cls.worker.stack_mark() < cls.worker.stack

if __name__ == '__main__':
    tests = unittest.defaultTestLoader.loadTestsFromTestCase(Compiled)
    result = unittest.TextTestRunner(verbosity=2).run(tests)
    sys.exit(0 if result.wasSuccessful() else 1)
