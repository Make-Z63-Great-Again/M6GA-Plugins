/* DOOM's sound effects: i_sound's effect half and the mixer behind it (48 kHz, 16 bit, stereo).
 * The mixer runs on the game's own task (plat.h: the platform calls snd_mix from its pump), so it needs no lock.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "cam_port.h"
#include "doomdef.h"
#include "z_zone.h"
#include "w_wad.h"
#include "i_sound.h"
#include "sounds.h"
#include "plat.h"
#pragma clang section data = "dm_data" bss = "dm_bss"

#define VOICES 8
typedef struct {
    const uint8_t *data;                /* 8 bit unsigned samples inside the cached lump; 0 = free */
    uint32_t at, end, step;             /* 20.12 sample position */
    int32_t left, right;                /* 0..256 */
    int lump, handle;
} voice_t;
static voice_t voices[VOICES];
static int next_handle;

static void free_voice(voice_t *v)
{
    int lump = v->lump;
    v->data = 0;
    for (int i = 0; i < VOICES; ++i) if (voices[i].data && voices[i].lump == lump) return;
    if (lumpcache[lump]) Z_ChangeTag(lumpcache[lump], PU_CACHE);
}
static voice_t *find_voice(int handle)
{
    for (int i = 0; i < VOICES; ++i) if (voices[i].data && voices[i].handle == handle) return &voices[i];
    return 0;
}
static void place(voice_t *v, int vol, int sep)
{
    /* id's panning: vol 0..15, sep 1..255 with 128 in the middle */
    if (vol < 0) vol = 0;
    if (vol > 15) vol = 15;
    int l = sep + 1, r = sep - 256;
    v->left = vol * (65536 - l * l) / (15 * 256);
    v->right = vol * (65536 - r * r) / (15 * 256);
    if (v->left < 0) v->left = 0;
    if (v->right < 0) v->right = 0;
}

void I_InitSound() {}
void I_UpdateSound(void) {}
void I_SubmitSound(void) {}
void I_ShutdownSound(void) {}
void I_SetChannels() { memset(voices, 0, sizeof voices); next_handle = 1; }
int I_GetSfxLumpNum(sfxinfo_t *sfx)
{
    char name[9];
    sprintf(name, "ds%s", (sfx->link ? sfx->link : sfx)->name);
    return W_CheckNumForName(name);
}
int I_StartSound(int id, int vol, int sep, int pitch, int priority)
{
    int lump = S_sfx[id].lumpnum, size;
    voice_t *v = 0;
    if (lump < 0 || (size = W_LumpLength(lump)) < 48) return 0;
    for (int i = 0; i < VOICES && !v; ++i) if (!voices[i].data) v = &voices[i];
    if (!v) return 0;
    /* A sound is never worth an "out of memory": leave the zone what a level may still ask for. */
    if (!lumpcache[lump] && Z_FreeMemory() < size + 400 * 1024) return 0;
    const uint8_t *p = W_CacheLumpNum(lump, PU_STATIC);
    uint32_t rate = p[2] | (uint32_t)p[3] << 8, count = p[4] | (uint32_t)p[5] << 8 | (uint32_t)p[6] << 16 | (uint32_t)p[7] << 24;
    if (count > (uint32_t)size - 8u) count = (uint32_t)size - 8u;
    v->lump = lump; v->data = p + 24;               /* 16 bytes of padding at each end */
    if (p[0] != 3 || p[1] || rate < 4000u || rate > 48000u || count < 40u || count > 1000000u) { free_voice(v); return 0; }
    v->at = 0; v->end = (count - 33u) << 12; v->step = (rate << 12) / 48000u;
    place(v, vol, sep);
    if (++next_handle <= 0) next_handle = 1;
    return v->handle = next_handle;
}
void I_StopSound(int handle) { voice_t *v = find_voice(handle); if (v) free_voice(v); }
int I_SoundIsPlaying(int handle) { return find_voice(handle) != 0; }
void I_UpdateSoundParams(int handle, int vol, int sep, int pitch) { voice_t *v = find_voice(handle); if (v) place(v, vol, sep); }

void snd_mix(int16_t *out, uint32_t frames)
{
    static int32_t sum[2 * 256];
    while (frames) {
        uint32_t n = frames < 256u ? frames : 256u;
        memset(sum, 0, n * 8u);
        for (int i = 0; i < VOICES; ++i) {
            voice_t *v = &voices[i];
            if (!v->data) continue;
            const uint8_t *d = v->data;
            uint32_t at = v->at, k = 0;
            for (; k < n && at < v->end; ++k, at += v->step) {
                int32_t a = d[at >> 12], b = d[(at >> 12) + 1u];
                int32_t s = ((a - 128) << 8) + (((b - a) * (int32_t)(at & 4095u)) >> 4);
                sum[2u * k] += s * v->left; sum[2u * k + 1u] += s * v->right;
            }
            v->at = at;
            if (at >= v->end) free_voice(v);
        }
        for (uint32_t k = 0; k < 2u * n; ++k) {
            int32_t s = sum[k] >> 8;
            *out++ = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        frames -= n;
    }
}
