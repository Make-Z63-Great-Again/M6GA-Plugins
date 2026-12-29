"""Replay the real photo_look pipeline against a git revision, with RAM-backed Port calls."""

import argparse
import ctypes as ct
import io
import itertools
import os
import random
import shutil
import statistics
import subprocess
import tempfile
import time
import zipfile
from pathlib import Path

from test_photo_look_host import HOST_MOCK_C, MOCK_SDK_H, PLUGIN_DIR, REPO_ROOT

DRIVER = HOST_MOCK_C + r"""
#include "common/fxphoto.c"
static uint32_t *counts;
static uint32_t stop_at, expire, takes, done_calls, stop_row;
int fxh_gate_enabled(void) { return 0; }
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    (void)name; (void)version; (void)binding;
    return FX_CAPABILITY;
}
FxResult fxh_call(uint64_t id, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply) {
    (void)id;
    if (op == FX_PHOTO_TAKE) {
        static FxServiceReply a;
        assert(!g_stop_flag && !takes);
        ++takes;
        a.bytes = sizeof now;
        memcpy(a.data, &now, sizeof now);
        *reply = &a;
        return FX_OK;
    }
    if (op == FX_PHOTO_DONE) {
        const FxPhotoDone *d = data;
        assert(bytes == sizeof *d && d->lease == now.lease);
        counts[4] = d->changed;
        ++done_calls;
        return expire && g_stop_flag ? FX_STALE : FX_OK;
    }
    const FxPhotoRows *r = data;
    assert(bytes == sizeof *r && r->lease == now.lease && r->rows && r->rows <= FX_PHOTO_ROWS_MAX);
    assert(r->stride >= now.width && r->every && r->first + (r->rows - 1) * r->every < now.height);
    assert(op == FX_PHOTO_READ || op == FX_PHOTO_WRITE);
    if (expire && g_stop_flag) return FX_STALE;
    ++counts[op == FX_PHOTO_WRITE];
    if (op == FX_PHOTO_READ) counts[2] += r->rows;
    for (unsigned i = 0; i < r->rows; ++i) {
        size_t off = (r->first + i * r->every) * now.width;
        uint8_t *y = (uint8_t *)(uintptr_t)r->y + i * r->stride;
        uint8_t *c = (uint8_t *)(uintptr_t)r->c + i * r->stride;
        if (op == FX_PHOTO_READ) {
            memcpy(y, g_img_y + off, now.width); memcpy(c, g_img_c + off, now.width);
        } else {
            memcpy(g_img_y + off, y, now.width); memcpy(g_img_c + off, c, now.width);
        }
    }
    if (op == FX_PHOTO_WRITE && stop_at && !g_stop_flag && r->first + r->rows >= stop_at) {
        stop_row = r->first + r->rows;
        g_stop_flag = 1;
    }
    return FX_OK;
}
void prepare(const char *cfg) {
    /* Capture the production module and its transfer size without entering the camera poll loop. */
    if (!m) { g_stop_flag = 1; body(); g_stop_flag = 0; }
    static const uint8_t cube[] = "LUT_3D_SIZE 2\n0.05 0 0\n1 .05 0\n.05 .9 0\n1 .95 0\n"
                                  ".05 0 .8\n1 .05 .8\n.05 .9 .8\n1 .95 .8\n";
    g_mock_cube = cube; g_mock_cube_len = sizeof cube - 1u;
    strcpy(g_mock_cube_name, "warm.cube");
    g_pause_calls = 1u; /* no lease during setup */
    g_load_cfg_len = snprintf(g_load_cfg, sizeof g_load_cfg, "P1S1L0%s\r\n%s\r\n\r\n", cfg+1, *cfg=='1'?"warm.cube":"");
    load_cfg();
    assert(apply() && !trouble() && g_lut_ready == (uint32_t)(*cfg == '1'));
}
void frame(uint8_t *planes, uint32_t w, uint32_t h, uint32_t posture, uint32_t *result) {
    counts = result;
    g_img_y = planes; g_img_c = planes + w * h;
    now = (FxPhotoPicture){.lease = seen + 1, .sequence = seen + 1, .posture = posture, .width = w, .height = h};
    g_breathe_calls = done_calls = 0;
    on_picture();
    counts[3] = g_breathe_calls;
    counts[5] = shots[(seen - 1u) % SHOTS].note[0];
    assert(done_calls == 1u && !lost && wrote == (counts[4] ? h : 0u));
}
uint32_t stop_frame(uint8_t *planes, uint32_t w, uint32_t h, uint32_t at, uint32_t stale) {
    uint32_t result[6] = {0};
    counts = result;
    g_img_y = planes; g_img_c = planes + w * h;
    now = (FxPhotoPicture){.lease = seen + 1, .sequence = seen + 1, .width = w, .height = h};
    registered = FX_OK;
    takes = done_calls = stop_row = 0;
    stop_at = at; expire = stale;
    pictures();
    assert(takes == 1u && done_calls == 1u && g_stop_flag && result[4]);
    assert(stale ? last_cut == 2u && wrote == stop_row : !last_cut && wrote == h);
    g_stop_flag = stop_at = expire = 0;
    return stop_row;
}
"""


def build(tmp, plugin, name):
    path = tmp / (name + (".dll" if os.name == "nt" else ".so"))
    cc = shutil.which("clang") or shutil.which("gcc")
    subprocess.run([cc, "-std=c11", "-O2", "-shared", "-fPIC", "-DFXP_TEST_SEED=0x12345679u",
                    f"-I{tmp}", f"-I{plugin}/include/common", f"-I{plugin}/include",
                    f"-I{plugin}/src/core", f"-I{plugin}/src", tmp / "driver.c",
                    *(plugin / "src/core" / f"{stem}.c" for stem in ("lut", "photofx", "film")),
                    "-o", path], check=True)
    lib = ct.CDLL(str(path))
    lib.prepare.restype = lib.frame.restype = None
    lib.stop_frame.restype = ct.c_uint32
    return lib


def compare(libs, name, cfg, pixels, w, h, posture, rounds=0):
    assert len(pixels) == 2 * w * h
    frames = [ct.create_string_buffer(len(pixels)) for _ in libs]
    samples = [[], []]
    stats = [None, None]
    for lib in libs:
        lib.prepare(cfg.encode())
    for n in range(rounds + 1):  # warm up, then alternate the order
        for i in (n % 2, 1 - n % 2):
            ct.memmove(frames[i], pixels, len(pixels))
            counts = (ct.c_uint32 * 6)()
            start = time.perf_counter_ns()
            libs[i].frame(frames[i], w, h, posture, counts)
            elapsed = (time.perf_counter_ns() - start) / 1e6
            if n:
                samples[i].append(elapsed)
            stats[i] = list(counts)
        context = (name, cfg, w, h, posture, n, stats)
        assert frames[0].raw == frames[1].raw, context
        old, new = stats
        stages = old[5]
        if "F0G0" in cfg and not stages & 8:  # no look, grain or effective haze
            stages &= ~4
        assert new[5] == stages and new[4] == bool(stages), context
        assert new[1] <= old[1] and new[2] <= old[2], context
        if name == "mono":
            assert new[:4] == [126, 126, h, 0] and new[5] == 4, context
        if not stages:
            assert not new[1] and frames[1].raw == pixels, context
    if not rounds:
        return
    print(f"{name:12} {w}x{h} {statistics.median(samples[0]):8.2f} -> {statistics.median(samples[1]):8.2f} ms "
          f"{stats[0]} -> {stats[1]} equal", flush=True)


def stop_replay(libs, pixels, w, h):
    original, candidate = libs
    for lib in libs:
        lib.prepare(b"0M0T0K0F7G0H0")
    expected = ct.create_string_buffer(pixels, len(pixels))
    original.frame(expected, w, h, 0, (ct.c_uint32 * 6)())
    assert expected.raw[w*h:] == bytes([128]) * (w*h)
    for at, stale in [(1, 0), (h * 4 // 5, 0), (h, 0), (h * 4 // 5, 1)]:
        output = ct.create_string_buffer(pixels, len(pixels))
        row = candidate.stop_frame(output, w, h, at, stale)
        if stale:
            assert at <= row < h
            for begin in (0, w*h):
                cut, end = begin + row*w, begin + w*h
                assert output[begin:cut] == expected[begin:cut] and output[cut:end] == pixels[cut:end]
        else:
            assert output.raw == expected.raw
        print(f"F7 STOP after row {row}: {'lease revoked, partial write detected' if stale else 'full frame equal'}")


def edges(libs):
    rng = random.Random(6048)
    count = total = 0

    def check(w, h, cfg, posture=0, mode="random"):
        nonlocal count, total
        pixels = rng.randbytes(2 * w * h)
        if mode == "light":
            pixels = pixels.translate(bytes(104 + x % 48 for x in range(256)))
        elif mode == "dark":
            pixels = bytes(w * h) + pixels[w * h:]
        elif mode == "bw":
            pixels = pixels.translate(bytes((x & 1) * 255 for x in range(256)))
        compare(libs, mode, cfg, pixels, w, h, posture)
        total += len(pixels)
        count += 1

    # Haze grid, partial bands, ring wrap, changes in blur scale, working size limits.
    for w, h in [(16, 16), (18, 17), (96, 96), (98, 97), (128, 2057), (254, 259), (256, 255),
                 (256, 256), (258, 257), (258, 321), (446, 349), (512, 513), (1008, 665), (1536, 1024),
                 (2266, 271), (2268, 273), (2270, 269), (3778, 267), (3780, 271), (5290, 259), (5292, 287),
                 (6048, 271), (6050, 271), (6802, 257), (6804, 267), (8256, 281), (8258, 321),
                 (256, 8256), (256, 8257)]:
        for j, posture in enumerate((0, 1, 2, 3, 255)):
            for mini, mist, mode in [(1, 0, "light"), (2, 2, "random"), (3, 3, "bw")]:
                i = j + mini
                cfg = f"{i%2}M{mini}T{mist}K{j*mini%5}F{i%8}G{i%7}H{i%4}" + ("C" if j % 2 else "")
                check(w, h, cfg, posture, mode)
        for mode in ("dark", "light"):
            check(w, h, "0M0T0K0F0G0H3C", mode=mode)
    for swap, m, t, k in itertools.product(("", "C"), range(4), range(4), range(5)):
        check(334, 369, f"0M{m}T{t}K{k}F0G0H0{swap}", 3 if swap else 0)
    for h in (2267, 2268, 3779, 3780, 5291, 5292, 6803, 6804, 8256):
        for m in (1, 2, 3):
            check(270, h, f"0M{m}T0K0F0G0H1" + ("C" if m % 2 else ""), 3 if m == 2 else 0)
    for posture in (1, 2, 3):
        check(6048, 4032, f"1M{posture}T2K1F7G6H3" + ("C" if posture % 2 else ""), posture, "light")
    print(f"{count} edge cases, {total} bytes equal", flush=True)

    # Each 256-pixel ramp is paired with one of all 65536 chroma combinations.
    pixels = bytes(range(256)) * 65536 + b"".join(x.to_bytes(2, "little") * 128 for x in range(65536))
    for swap in ("", "C"):
        compare(libs, "LUT domain", "1M0T0K0F0G0H0" + swap, pixels, 4096, 4096, 0)
    print("256^3 LUT inputs, both chroma orders equal", flush=True)

    # The film grid is indexed by Y0+Y1, Cb, Cr. Also exercise the most unequal luma pair.
    ramp = b"".join(bytes([i // 2, (i + 1) // 2]) for i in range(511)) + bytes([0, 255])
    for first in range(0, 65536, 8192):
        chroma = b"".join(x.to_bytes(2, "little") * 512 for x in range(first, first + 8192))
        compare(libs, "F7 grid", "0M0T0K0F7G0H0", ramp * 8192 + chroma, 8192, 1024, 0)
    print("F7: all 511 luma sums x 65536 chroma pairs equal", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", nargs="?", default="3f56371")
    parser.add_argument("rounds", nargs="?", type=int, default=5)
    parser.add_argument("--edges", action="store_true", help="also replay boundary cases and the entire LUT domain")
    args = parser.parse_args()
    if args.rounds <= 0 or not __debug__:
        parser.error("positive rounds and Python assertions required")
    base = subprocess.check_output(["git", "rev-parse", "--verify", "--end-of-options", args.base + "^{commit}"],
                                   cwd=REPO_ROOT, text=True).strip()
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        archive = subprocess.check_output(["git", "archive", "--format=zip", base, "--",
                                           "plugins/photo_look/src", "plugins/photo_look/include"], cwd=REPO_ROOT)
        with zipfile.ZipFile(io.BytesIO(archive)) as sources:
            sources.extractall(tmp)
        (tmp / "fenestra_sdk.h").write_text(MOCK_SDK_H, encoding="utf-8")
        (tmp / "driver.c").write_text(DRIVER, encoding="utf-8")
        libs = [build(tmp, tmp / "plugins/photo_look", "original"), build(tmp, PLUGIN_DIR, "candidate")]
        try:
            w, h = 6048, 4032
            size = w * h
            pixels = random.Random(6).randbytes(2 * size)
            print(f"{base} vs working tree, median of {args.rounds} after warm-up")
            print("[read calls, write calls, rows read, queries, changed, stages]")
            compare(libs, "mono", "0M0T0K0F7G0H0", pixels, w, h, 0, args.rounds)
            stop_replay(libs, pixels, w, h)
            for name, cfg in [("off", "0M0T0K0F0G0H0"), ("night", "0M0T0K0F0G0H2"),
                              ("haze", "0M0T0K0F0G0H2"), ("look", "0M0T0K0F5G0H0"),
                              ("lut", "1M0T0K0F0G0H0"), ("lut+film", "1M0T0K0F5G2H0"),
                              ("mini", "0M1T0K0F0G0H0"), ("mist", "0M0T2K0F0G0H0"),
                              ("keep", "0M0T0K3F0G0H0"), ("all", "1M1T2K3F5G2H2C"),
                              ("night+lut", "1M0T0K0F0G0H2"), ("lut-ramp", "1M0T0K0F0G0H0"),
                              ("lut-flat", "1M0T0K0F0G0H0")]:
                source = pixels
                if name in ("night", "night+lut", "haze", "all"):
                    source = pixels.translate(bytes((x % 48 + 104) for x in range(256)))
                    if name.startswith("night"):
                        source = bytes([32]) * size + source[size:]
                elif name == "lut-ramp":
                    source = bytes(range(256)) * (size // 256) + bytes([126, 142, 123, 145]) * (size // 4)
                elif name == "lut-flat":
                    source = bytes([132]) * size + bytes([128]) * size
                compare(libs, name, cfg, source, w, h, 0, args.rounds)
            if args.edges:
                edges(libs)
        finally:
            if os.name == "nt":
                import _ctypes
                for lib in libs:
                    _ctypes.FreeLibrary(lib._handle)


if __name__ == "__main__":
    main()
