"""Host unit tests for shutter WAV decoder/resampler and port_wav_shutter.h ABI."""
from __future__ import annotations

from pathlib import Path
import json
import os
import shutil
import subprocess
import tempfile
import unittest

PLUGIN_DIR = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "wav.h"
#include "port_wav_shutter.h"

static const uint8_t *g_data;
static uint32_t g_len;
static uint32_t g_pos;
static int opened;

static int m_open(const char *path, int mode) {
    (void)mode;
    if (!path || !g_data) return -1;
    assert(!opened);
    opened = 1;
    g_pos = 0u;
    return 0;
}
static int m_read(int fd, void *buf, uint32_t n) {
    assert(opened && fd == 0 && n <= 256u);
    if (g_pos >= g_len) return 0;
    uint32_t avail = g_len - g_pos;
    uint32_t take = n < avail ? n : avail;
    memcpy(buf, g_data + g_pos, take);
    g_pos += take;
    return (int)take;
}
static int m_seek(int fd, int64_t off) {
    assert(opened && fd == 0);
    if (off < 0 || (uint64_t)off > (uint64_t)g_len) return -1;
    g_pos = (uint32_t)off;
    return (int)g_pos;
}
static int m_close(int fd) { assert(opened && fd == 0); opened = 0; return 0; }

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint32_t make_wav(uint8_t *out, uint16_t fmt, uint16_t ch, uint32_t rate,
                         uint16_t bits, uint32_t frames) {
    uint32_t stride = (uint32_t)ch * (bits / 8u);
    uint32_t dbytes = frames * stride;
    memcpy(out + 0, "RIFF", 4);
    put32(out + 4, 36u + dbytes);
    memcpy(out + 8, "WAVE", 4);
    memcpy(out + 12, "fmt ", 4);
    put32(out + 16, 16u);
    put16(out + 20, fmt);
    put16(out + 22, ch);
    put32(out + 24, rate);
    put32(out + 28, rate * stride);
    put16(out + 32, (uint16_t)stride);
    put16(out + 34, bits);
    memcpy(out + 36, "data", 4);
    put32(out + 40, dbytes);
    for (uint32_t i = 0u; i < frames; ++i) {
        int16_t s = (int16_t)((i & 1u) ? 10000 : -10000);
        if (bits == 16u) {
            for (uint16_t c = 0u; c < ch; ++c)
                put16(out + 44u + i * stride + c * 2u, (uint16_t)s);
        } else {
            for (uint16_t c = 0u; c < ch; ++c)
                out[44u + i * stride + c] = 128u;
        }
    }
    return 44u + dbytes;
}

int main(void) {
    assert(sizeof(WavsStatus) == 40u);
    assert(sizeof(WavsNativeList) == 424u);
    assert(sizeof(WavsNativeEvent) == 16u);

    struct host h;
    memset(&h, 0, sizeof(h));
    h.open = m_open;
    h.read = m_read;
    h.seek = m_seek;
    h.close = m_close;

    static uint8_t wav[44u + 72001u * 4u];
    static uint8_t pcm[288000];

    /* 1) 48 kHz 16-bit stereo passthrough + 192 B align + fade-out */
    g_data = wav;
    g_len = make_wav(wav, 1u, 2u, 48000u, 16u, 100u);
    int64_t n = wav_load(&h, "SHUTTER_SOUND/T1.WAV", pcm, (uint32_t)sizeof(pcm));
    assert(n > 0 && (n % 192) == 0);
    /* Last decoded frame (index 99) faded to 0 */
    assert(pcm[99u * 4u] == 0u && pcm[99u * 4u + 1u] == 0u);

    /* 2) 16 kHz 16-bit mono -> 48 kHz stereo (3x frames) */
    g_len = make_wav(wav, 1u, 1u, 16000u, 16u, 100u);
    n = wav_load(&h, "SHUTTER_SOUND/T2.WAV", pcm, (uint32_t)sizeof(pcm));
    assert(n == 1344); /* 300 frames * 4 = 1200 -> padded to 7 * 192 = 1344 */

    /* 3) 22.05 kHz 16-bit stereo -> 48 kHz stereo */
    g_len = make_wav(wav, 1u, 2u, 22050u, 16u, 100u);
    n = wav_load(&h, "SHUTTER_SOUND/T3.WAV", pcm, (uint32_t)sizeof(pcm));
    assert(n > 0 && (n % 192) == 0);

    /* 4) Reject non-PCM (IEEE float fmt=3) */
    g_len = make_wav(wav, 3u, 2u, 48000u, 16u, 64u);
    assert(wav_load(&h, "SHUTTER_SOUND/BAD1.WAV", pcm, (uint32_t)sizeof(pcm)) == -3);

    /* 5) Reject 8-bit PCM */
    g_len = make_wav(wav, 1u, 1u, 48000u, 8u, 64u);
    assert(wav_load(&h, "SHUTTER_SOUND/BAD2.WAV", pcm, (uint32_t)sizeof(pcm)) == -3);

    /* 6) Reject non-RIFF */
    memcpy(wav, "NOPE", 4);
    assert(wav_load(&h, "SHUTTER_SOUND/BAD3.WAV", pcm, (uint32_t)sizeof(pcm)) == -2);

    /* A truncated clip must release slot zero before the next full 1.5 s clip. */
    g_len = make_wav(wav, 1u, 2u, 48000u, 16u, 72000u) - 1u;
    assert(wav_load(&h, "short.wav", pcm, sizeof pcm) == -5);
    for (uint32_t frames = 72000u; frames <= 72001u; ++frames) {
        g_len = make_wav(wav, 1u, 2u, 48000u, 16u, frames);
        assert(wav_load(&h, "full.wav", pcm, sizeof pcm) == (int64_t)sizeof pcm);
        assert(!opened && g_pos == 44u + sizeof pcm);
        assert(!memcmp(pcm, wav + 44u, sizeof pcm - 32u * 4u));
        assert(!memcmp(pcm + sizeof pcm - 4u, "\0\0\0\0", 4u));
    }

    printf("SHUTTER WAV & ABI HOST PASS\n");
    return 0;
}
'''


class ShutterHostTests(unittest.TestCase):
    def test_single_plugin_install_requires_sample_wav(self) -> None:
        manifest = json.loads((PLUGIN_DIR / "plugin.json").read_text(encoding="utf-8"))
        target = "FENESTRA/SHUTTER_SOUND/HAJIMI.WAV"
        samples = [a for a in manifest["assets"] if a["card_path"] == target]
        self.assertEqual(len(samples), 1)
        self.assertIs(samples[0]["required"], True)
        self.assertEqual(samples[0]["source"], "assets/HAJIMI.WAV")
        self.assertTrue((PLUGIN_DIR / samples[0]["source"]).is_file())

    def test_menu_fallback_and_persistence(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR") or PLUGIN_DIR.parents[2] / "M6GA-Fenestra")
        if not cc or not (sdk / "include/fenestra_sdk.h").is_file():
            self.skipTest("requires a C compiler and Fenestra SDK headers")
        upstream = sdk / "src/platform/z63_c201/module_services/port_abi/port_wav_shutter.h"
        if upstream.is_file():
            # Compare definitions and layouts, ignoring comment-only changes between Ports.
            def declarations(header: Path) -> bytes:
                return subprocess.check_output([cc, "-E", "-P", "-dD", "-x", "c", str(header)])
            self.assertEqual(declarations(PLUGIN_DIR / "include/port_wav_shutter.h"), declarations(upstream))
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "choices"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", f"-I{sdk / 'include'}",
                f"-I{PLUGIN_DIR / 'include/common'}", f"-I{PLUGIN_DIR / 'include'}", f"-I{PLUGIN_DIR / 'src'}",
                str(PLUGIN_DIR / "tests/choices.c"), "-o", str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True, timeout=10)

    def test_wav_decoder_and_abi(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        if not cc:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            src = tdir / "shutter_test.c"
            exe = tdir / "shutter_test"
            src.write_text(HARNESS, encoding="utf-8")
            cmd = [
                cc, "-std=c11", "-O1", "-Wall", "-Wextra",
                f"-I{PLUGIN_DIR / 'include/common'}",
                f"-I{PLUGIN_DIR / 'include'}",
                f"-I{PLUGIN_DIR / 'src'}",
                str(src),
                str(PLUGIN_DIR / "src/wav.c"),
                "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f"compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"test failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
