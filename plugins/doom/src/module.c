/* DOOM for the Nikon Z6III (firmware C2.01) as a Fenestra native module: the camera side.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Fenestra > External modules > DOOM: row 0 starts the game, row 1 shows the state. The game runs on the module's
 * own task and draws into the screen layer of the monitor that is on; the camera's picture under it is kept
 * packed and put back at the end. While it runs the firmware sees no button of the game (hooks.S). All of the
 * game's memory is taken at the start and given back at the end. */
#include "fxhost.h"
#include "plat.h"
#include "video.h"
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);

/* ---- machine ---- */
static uint64_t ticks(void) { uint64_t v; __asm__ volatile("isb\n mrs %0, cntvct_el0" : "=r"(v)); return v; }
static uint64_t hertz(void) { uint64_t v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v; }
static uint32_t now_ms(void) { uint64_t f = hertz(); return f ? (uint32_t)(ticks() / (f / 1000u)) : 0u; }
static int can_write(uint64_t va)
{
    uint64_t par, daif;
    __asm__ volatile("mrs %1, daif\n msr daifset, #3\n at s1e1w, %2\n isb\n mrs %0, par_el1\n msr daif, %1"
                     : "=&r"(par), "=&r"(daif) : "r"(va));
    return !(par & 1u);
}
static uint32_t reg(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
static void flush(const void *p, uint32_t n)
{
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)63;
    for (; a < (uintptr_t)p + n; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a));
    __asm__ volatile("dsb ish");
}

/* ---- memory: every block of a game is in one list, so leaving the engine from anywhere frees all ---- */
static uintptr_t fw_alloc, fw_release;
typedef struct block { struct block *next, *prev; } Block;
static Block blocks = {&blocks, &blocks};
static void *raw_alloc(uint32_t n) { return ((void *(*)(uint32_t, uint32_t))fw_alloc)(n, 0u); }
static void raw_free(void *p) { ((void (*)(void *))fw_release)(p); }
void *plat_alloc(uint32_t bytes)
{
    if (bytes > 0x4000000u) return 0;
    Block *b = raw_alloc(bytes + (uint32_t)sizeof(Block));
    if (!b) return 0;
    b->next = blocks.next; b->prev = &blocks; b->next->prev = b; blocks.next = b;
    return b + 1;
}
void plat_free(void *p)
{
    if (!p) return;
    Block *b = (Block *)p - 1;
    b->next->prev = b->prev; b->prev->next = b->next;
    raw_free(b);
}
static void free_all(void) { while (blocks.next != &blocks) plat_free(blocks.next + 1); }
void *plat_keep(uint32_t bytes) { return fxh_alloc(bytes); }
void *plat_zone(int *bytes)
{
    /* the largest zone that still leaves the camera one block of 1.5 MiB */
    for (uint32_t k = 5120u; k >= 2560u; k -= 512u) {
        void *z = plat_alloc(k * 1024u);
        if (!z) continue;
        void *rest = raw_alloc(1536u * 1024u);
        if (rest) { raw_free(rest); *bytes = (int)(k * 1024u); return z; }
        plat_free(z);
    }
    return 0;
}

/* ---- files ---- */
static void pump(void);
static int fds[8];                                          /* open files, closed at the end (fd + 1) */
int plat_open(const char *path, int write)
{
    int f = fxh_open(path, write ? HOST_WRITE : HOST_READ);
    if (f < 0) return -1;
    for (uint32_t i = 0; i < 8u; ++i) if (!fds[i]) { fds[i] = f + 1; return f; }
    (void)fxh_close(f);
    return -1;
}
int plat_close(int f)
{
    for (uint32_t i = 0; i < 8u; ++i) if (fds[i] == f + 1) fds[i] = 0;
    return fxh_close(f);
}
int plat_read(int f, void *buf, int bytes)
{
    int done = 0;
    while (done < bytes) {
        int k = bytes - done > 32768 ? 32768 : bytes - done, n = fxh_read(f, (uint8_t *)buf + done, (uint32_t)k);
        pump();
        if (n < 0) return -1;
        if (!n) break;
        done += n;
    }
    return done;
}
int plat_write(int f, const void *buf, int bytes)
{
    int done = 0;
    while (done < bytes) {
        int k = bytes - done > 32768 ? 32768 : bytes - done, n = fxh_write(f, (const uint8_t *)buf + done, (uint32_t)k);
        if (n <= 0) return -1;
        done += n;
    }
    return done;
}
int plat_seek(int f, int offset) { return fxh_seek(f, offset) < 0 ? -1 : offset; }
int plat_size(int f) { int64_t n = fxh_size(f); return n < 0 || n > 0x7fffffff ? -1 : (int)n; }
/* The engine's text: repeated lines and a flood must not push out what play() writes at the end. */
static uint32_t log_used, held_seen;
void plat_log(const char *t)
{
    static char last[64];
    uint32_t n = 0, same = 0;
    while (t[n]) ++n;
    if (n > 1u && n < sizeof last) while (same <= n && t[same] == last[same]) ++same;
    if (same > n) return;
    if (log_used + n > 2400u) return;
    if (n > 1u && n < sizeof last) memcpy(last, t, n + 1u);
    log_used += n;
    fxh_log(t);
}

/* ---- buttons ---- */
struct keys {                                               /* layout known to hooks.S */
    volatile uint32_t active, head;
    volatile uint64_t until;
    volatile uint32_t dropped, sound; uint8_t *volatile ring_at; volatile uint32_t given; uint8_t pad[92], keep[128], copy[128], ring[16][128];
};
_Static_assert(sizeof(struct keys) == 0x180 + 16 * 128, "hooks.S");
static struct keys *keys;
static uint32_t tail, last_held;
#define CAVE 0x417d0000u
#define MAGIC 0x4d4f4f44u                                   /* "DOOM" */
#define KEYS_SITE 0x41011978u
#define TOUCH_SITE 0x40d5a058u
#define SHUTTER_SITE 0x40fc7d7cu
#define SOUND_SITE 0x40e4383cu                              /* sound task: "bl set buffer" */
#define SET_BUFFER 0x40e42878u
#define TOUCHED 0x403a1b88u                                 /* the menu's "something was operated now" (which) */
extern const uint32_t hook_keys[], hook_keys_back[], hook_touch[], hook_touch_back[], hook_shutter[], hook_shutter_back[], hook_sound[], hook_sound_back[], hook_state[], hook_end[];

/* report byte of each game button (decoder 0x41011978; read off in the emulator, the stick's directions
   only from the decoder's bit order) */
static const struct { uint8_t at; uint32_t button; } map[] = {
    {0x22, B_RIGHT}, {0x23, B_LEFT}, {0x24, B_UP}, {0x25, B_DOWN},
    {0x26, B_RIGHT | B_UP}, {0x27, B_RIGHT | B_DOWN}, {0x28, B_LEFT | B_UP}, {0x29, B_LEFT | B_DOWN},
    {0x2a, B_OK}, {0x4a, B_OK}, {0x33, B_OK},
    {0x2b, B_SRIGHT}, {0x2c, B_SLEFT}, {0x2d, B_SUP}, {0x2e, B_SDOWN},
    {0x2f, B_SRIGHT | B_SUP}, {0x30, B_SRIGHT | B_SDOWN}, {0x31, B_SLEFT | B_SUP}, {0x32, B_SLEFT | B_SDOWN},
    {0x08, B_FULL}, {0x1b, B_AFON}, {0x43, B_MENU}, {0x44, B_PLAY}, {0x48, B_I},
    {0x4b, B_ZIN}, {0x4c, B_ZOUT}, {0x45, B_DEL}, {0x3b, B_FN1}, {0x3c, B_FN2},
};
#define DIAL_MAIN 0x0bu
#define DIAL_SUB 0x0cu
/* hidden from the firmware as well, without a use in the game */
static const uint8_t hide[] = {0x07, 0x09, 0x10, 0x15, 0x16, 0x1c, 0x3d, 0x3e, 0x46, 0x47, 0x49, 0x4d, 0x4e, 0x53, DIAL_MAIN, DIAL_SUB};

static uint32_t branch(uint32_t from, uint32_t to) { return 0x14000000u | (((to - from) >> 2) & 0x3ffffffu); }
static int put_words(uint32_t at, const uint32_t *w, uint32_t n)
{
    while (n) {
        uint32_t k = (64u - (at & 63u)) / 4u;
        if (k > n) k = n;
        if (fxh_patch(at, w, k, 0)) return 0;
        at += 4u * k; w += k; n -= k;
    }
    return 1;
}
static int install(void)
{
    static const uint32_t stock[3] = {0xd10303ffu, 0xaa0103e2u, 0xa9bf4ffeu};
    static const uint32_t touched[4] = {0xf81e0ffeu, 0xa9014ff4u, 0xd2869413u, 0x2a0003f4u};
    uint32_t n = (uint32_t)(hook_end - hook_keys), code = CAVE + 64u, w[160];
    uint32_t state = (uint32_t)(hook_state - hook_keys);
    if (n > 160u || !fxh_words_equal(KEYS_SITE, &stock[0], 1u) || !fxh_words_equal(TOUCH_SITE, &stock[1], 1u) ||
        !fxh_words_equal(SHUTTER_SITE, &stock[2], 1u) || !fxh_words_equal(TOUCHED, touched, 4u)) return 0;
    for (uint32_t i = 0; i < n; ++i) w[i] = hook_keys[i];
    w[hook_keys_back - hook_keys] = branch(code + 4u * (uint32_t)(hook_keys_back - hook_keys), KEYS_SITE + 4u);
    w[hook_touch_back - hook_keys] = branch(code + 4u * (uint32_t)(hook_touch_back - hook_keys), TOUCH_SITE + 4u);
    w[hook_shutter_back - hook_keys] = branch(code + 4u * (uint32_t)(hook_shutter_back - hook_keys), SHUTTER_SITE + 4u);
    w[hook_sound_back - hook_keys] = branch(code + 4u * (uint32_t)(hook_sound_back - hook_keys), SET_BUFFER);
    /* The page keeps its contents through the power switch, so whatever it holds is of an earlier start and its state
       block is not ours any more: always write all of it, before the branches to it go in. */
    if (!(keys = fxh_alloc(sizeof *keys))) return 0;
    uint64_t s = (uint64_t)(uintptr_t)keys;
    w[state] = (uint32_t)s; w[state + 1u] = (uint32_t)(s >> 32);
    static const uint32_t magic = MAGIC;
    memset(keys, 0, sizeof *keys);
    __asm__ volatile("dmb ish");
    if (!put_words(code, w, n) || !put_words(CAVE, &magic, 1u)) return 0;
    keys->active = 0;
    memset(keys->keep, 0xff, sizeof keys->keep);
    for (uint32_t i = 0; i < sizeof map / sizeof map[0]; ++i) keys->keep[map[i].at] = 0;
    for (uint32_t i = 0; i < sizeof hide; ++i) keys->keep[hide[i]] = 0;
    uint32_t a = branch(KEYS_SITE, code), b = branch(TOUCH_SITE, code + 4u * (uint32_t)(hook_touch - hook_keys)),
             c = branch(SHUTTER_SITE, code + 4u * (uint32_t)(hook_shutter - hook_keys));
    return !fxh_patch(KEYS_SITE, &a, 1u, &stock[0]) && !fxh_patch(TOUCH_SITE, &b, 1u, &stock[1]) &&
           !fxh_patch(SHUTTER_SITE, &c, 1u, &stock[2]);
}

/* ---- sound ----
 * The firmware's sound task plays an endless sound at the camera's own volume; hook_sound gives it a ring of
 * CHUNKS x 512 frames. The player reads the ring straight from memory, chunk after chunk. The game's task keeps
 * a few chunks mixed ahead of it and wipes what has been played, so a late game is silent and does not stutter.
 * Not having sound never stops the game. */
#define SOUND_PLAY 0x40e4043cu                              /* (sound, times, 0, callback): 0 when refused */
#define SOUND_STOP 0x40e407bcu
#define SOUND_ID 5u
#define SOUND_STATE 0xa03ab95e4ull                          /* 0 idle, 1 playing, 2 ending; +0x18 +12 = sound */
#define SOUND_NOW 0xa03ab95fcull
#define SOUND_VOLUME 0xa03ab9514ull                         /* 1..5, else off */
#define SLOTS 0xa02e7f4e0ull                                /* player: 0x40 each; +0 buffer, +0x30 next chunk */
#define CHUNKS 16u
#define CHUNK_BYTES 2048u
#define AHEAD 6u
static uint8_t *ring;
static uint32_t sound_ok, sound_on, sound_run, next_q, written, wiped, abs_q, last_pump, last_try, gaps, starts, refused, longest, chunks, loudest;
static void sound_install(void)
{
    static const uint32_t play[1] = {0xa9015ff8u}, stop[2] = {0xa9bf4ffeu, 0x52800300u};
    static const uint32_t set[2] = {0xd101c3ffu, 0xa9064ffeu};
    /* not the first word of SOUND_PLAY: the shutter-sound module has its branch there */
    uint32_t was = branch(SOUND_SITE, SET_BUFFER) | 0x80000000u, now = branch(SOUND_SITE, CAVE + 64u + 4u * (uint32_t)(hook_sound - hook_keys)) | 0x80000000u;
    if (!fxh_words_equal(SOUND_PLAY + 4u, play, 1u) || !fxh_words_equal(SOUND_STOP, stop, 2u) || !fxh_words_equal(SET_BUFFER, set, 2u) ||
        !fxh_words_equal(SOUND_SITE, &was, 1u)) return;
    /* never given back: the player may still read it a moment after a game */
    uint8_t *p = fxh_alloc(CHUNKS * CHUNK_BYTES + 128u);
    if (!p) return;
    ring = (uint8_t *)(((uintptr_t)p + 63u) & ~(uintptr_t)63u);
    memset(ring, 0, CHUNKS * CHUNK_BYTES); flush(ring, CHUNKS * CHUNK_BYTES);
    keys->ring_at = ring;
    __asm__ volatile("dmb ish");
    sound_ok = !fxh_patch(SOUND_SITE, &now, 1u, &was);
}
static uint32_t word(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
/* the player's slot that plays the ring, 0 when none does */
static uint64_t slot(void)
{
    if (word(SOUND_STATE) != 1u || word(SOUND_NOW) != SOUND_ID) return 0;
    for (uint32_t i = 0; i < 2u; ++i)
        if (*(uint8_t *volatile const *)(uintptr_t)(SLOTS + 0x40u * i) == ring) return SLOTS + 0x40u * i;
    return 0;
}
static uint8_t *chunk(uint32_t n) { return ring + (n % CHUNKS) * CHUNK_BYTES; }
static void wipe(uint32_t n) { memset(chunk(n), 0, CHUNK_BYTES); flush(chunk(n), CHUNK_BYTES); }
static void pump(void)
{
    if (!sound_ok || !sound_on) return;
    uint32_t t = now_ms(), since = t - last_pump;
    if (since < 4u) return;
    last_pump = t;
    uint64_t s = slot();
    if (!s) {
        sound_run = 0;
        if (t - last_try < 500u || word(SOUND_STATE)) return;   /* busy with a sound of the camera: later */
        last_try = t;
        memset(ring, 0, CHUNKS * CHUNK_BYTES); flush(ring, CHUNKS * CHUNK_BYTES);
        keys->sound = SOUND_ID;
        __asm__ volatile("dmb ish");
        if (((uint32_t (*)(uint32_t, uint32_t, uint32_t, void *))(uintptr_t)SOUND_PLAY)(SOUND_ID, 0u, 0u, 0) & 1u) ++starts;
        else ++refused;
        return;
    }
    uint32_t q = word(s + 0x30u) % CHUNKS;                  /* next chunk to be queued: q-1 waits, q-2 plays */
    if (sound_run && since > longest) longest = since;
    if (!sound_run || since > 120u) {                       /* start, or away so long that the count is lost */
        if (sound_run) ++gaps;
        sound_run = 1; abs_q = CHUNKS * 4u + q; written = abs_q + 1u; wiped = written;
        for (uint32_t i = 1; i < CHUNKS - 2u; ++i) wipe(abs_q + i);
        wiped = abs_q - 2u;
    } else {
        abs_q += (q - next_q) % CHUNKS; chunks += (q - next_q) % CHUNKS;
        if (written - abs_q - 1u >= CHUNKS) { ++gaps; written = abs_q + 1u; }    /* played past what was mixed */
        while ((int32_t)(abs_q - 2u - wiped) > 0) wipe(wiped++);
    }
    next_q = q;
    while ((int32_t)(abs_q + AHEAD - written) > 0) {
        snd_mix((int16_t *)(void *)chunk(written), CHUNK_BYTES / 4u);
        for (uint32_t i = 0; i < CHUNK_BYTES / 2u; i += 7u) { int v = ((const int16_t *)(void *)chunk(written))[i]; if (v < 0) v = -v; if ((uint32_t)v > loudest) loudest = (uint32_t)v; }
        flush(chunk(written), CHUNK_BYTES);
        ++written;
    }
}
static void sound_stop(void)
{
    if (!sound_ok) return;
    keys->sound = 0;
    for (uint32_t i = 0; i < 40u && slot(); ++i) {
        if (!(i % 20u)) (void)((uint32_t (*)(void))(uintptr_t)SOUND_STOP)();
        fxh_sleep(25u);
    }
    sound_run = 0;
}

static void renew(void)
{
    static uint64_t told;
    uint64_t t = ticks();
    keys->until = t + hertz() * 6u;
    /* The firmware sees no button, so its power-off delay would close the menu under the game. */
    if (keys->active && t - told > hertz() * 2u) { told = t; ((void (*)(uint32_t))(uintptr_t)TOUCHED)(3u); }
}
static void take_keys(void)
{
    tail = keys->head; last_held = 0;
    renew();
    __asm__ volatile("dmb ish");
    keys->active = 1u;
}
static void give_keys(void) { keys->active = 0; }
int plat_keys(PlatKeys *out)
{
    uint32_t head = keys->head;
    if (head == tail) return 0;
    if (head - tail > 15u) tail = head - 15u;               /* fell behind: the oldest are gone */
    __asm__ volatile("dmb ish");
    const uint8_t *r = keys->ring[tail++ & 15u];
    out->held = 0;
    for (uint32_t i = 0; i < sizeof map / sizeof map[0]; ++i) if (r[map[i].at]) out->held |= map[i].button;
    out->dial = (int8_t)r[DIAL_MAIN] + (int8_t)r[DIAL_SUB];
    last_held = out->held; held_seen |= out->held;
    return 1;
}
/* The game's last press must not reach the menu: wait until everything is let go. */
static void wait_released(void)
{
    PlatKeys k;
    for (uint32_t t = 0; t < 250u && !fxh_stopping(); ++t) {
        renew();
        while (plat_keys(&k)) {}
        if (!last_held) break;
        fxh_sleep(20u);
    }
}

/* ---- screen ---- */
#define UNIT_REAR 0x15484000u
#define UNIT_EVF 0x15480000u
static uint8_t *colour, *alpha;                             /* the buffer in use */
static uint32_t *pack_c, *pack_a;   /* the camera's picture */
static uint32_t paused_ms, frames, slow_ms;

/* The buffer the running display unit shows; 0 when no unit shows a layer of the known form. */
static int find(uint8_t **c, uint8_t **a)
{
    static const uint32_t units[2] = {UNIT_REAR, UNIT_EVF};
    static uint64_t good_c[4], good_a[4]; static uint32_t good_n;
    for (uint32_t i = 0; i < 2u; ++i) {
        uint64_t u = units[i];
        if ((reg(u + 0x1200u) & 3u) != 3u || (reg(u + 0x2100u) & 3u) != 3u) continue;
        if ((reg(u + 0x2200u) & 7u) != 6u || reg(u + 0x2204u) != (SCR_W | SCR_H << 16) || reg(u + 0x2400u) != (SCR_W | SCR_H << 16)) continue;
        if (!(reg(u + 0x2640u) & 1u) || reg(u + 0x2600u) || (reg(u + 0x2580u) & 0xffffu) != C_STRIDE || (reg(u + 0x25c0u) & 0xffffu) != A_STRIDE) continue;
        uint64_t cb = reg(u + 0x2440u) | (uint64_t)(reg(u + 0x2444u) & 15u) << 32, ab = reg(u + 0x2500u) | (uint64_t)(reg(u + 0x2504u) & 15u) << 32;
        if (cb < 0xe00000000ull || ab < 0xe00000000ull || (cb & 63u) || (ab & 63u)) continue;   /* bus address: memory + 0x400000000 */
        cb -= 0x400000000ull; ab -= 0x400000000ull;
        int known = 0, ok = 1;
        for (uint32_t k = 0; k < 4u; ++k) if (good_c[k] == cb && good_a[k] == ab) known = 1;
        if (!known) {
            for (uint64_t p = cb & ~0xfffull; ok && p < cb + SCR_H * C_STRIDE; p += 0x1000u) ok = can_write(p);
            for (uint64_t p = ab & ~0xfffull; ok && p < ab + SCR_H * A_STRIDE; p += 0x1000u) ok = can_write(p);
            if (!ok) continue;
            good_c[good_n & 3u] = cb; good_a[good_n++ & 3u] = ab;
        }
        *c = (uint8_t *)(uintptr_t)cb; *a = (uint8_t *)(uintptr_t)ab;
        return 1;
    }
    return 0;
}
static uint32_t *pack(const uint8_t *plane, uint32_t bytes)
{
    for (uint32_t cap = 131072u; cap <= 1048576u; cap *= 2u) {
        uint32_t *t = plat_alloc(cap);
        if (!t) return 0;
        uint32_t used = vid_pack(plane, bytes, t, cap / 4u);
        uint32_t *o = used ? plat_alloc(used) : 0;
        if (o) memcpy(o, t, used);
        plat_free(t);
        if (used) return o;
    }
    return 0;
}
static int keep_picture(void)
{
    pack_c = pack_a = 0;
    if (!find(&colour, &alpha)) return 0;
    pack_c = pack(colour, SCR_H * C_STRIDE);
    pack_a = pack_c ? pack(alpha, SCR_H * A_STRIDE) : 0;
    return pack_a != 0;
}
static void put_picture_back(void)
{
    uint8_t *c, *a;
    if (!pack_a || !find(&c, &a)) return;
    /* the same menu, whichever of the firmware's buffers is up now */
    vid_unpack(c, SCR_H * C_STRIDE, pack_c); flush(c, SCR_H * C_STRIDE);
    vid_unpack(a, SCR_H * A_STRIDE, pack_a); flush(a, SCR_H * A_STRIDE);
}

/* ---- the game's view of time and screen ---- */
static int leaving;
uint32_t plat_ms(void) { return now_ms() - paused_ms; }
void plat_sleep(uint32_t ms)
{
    do { uint32_t k = ms > 10u ? 10u : ms ? ms : 1u; fxh_sleep(k); pump(); ms -= ms < k ? ms : k; } while (ms);
}
int plat_stop(void) { renew(); return leaving || fxh_stopping(); }
void plat_palette(const uint8_t *rgb) { vid_palette(rgb); }
void plat_frame(const uint8_t *s)
{
    uint8_t *c, *a;
    renew();
    if (!find(&c, &a)) {
        /* The monitor went off (standby, eye at the finder, another screen): stop the clock, give the buttons
           back so that a press wakes the camera, and go on when the layer is there again. */
        uint32_t from = now_ms(), gone = 0;
        give_keys();
        sound_stop();
        while (!fxh_stopping() && !find(&c, &a)) {
            fxh_sleep(100u);
            if (now_ms() - from > 180000u) { leaving = 1; gone = 1; break; }     /* three minutes: give the memory back */
        }
        if (gone || fxh_stopping()) return;
        fxh_sleep(300u);                                    /* the waking press is over */
        paused_ms += now_ms() - from;
        take_keys();
        colour = 0;
        if (!find(&c, &a)) return;
    }
    if (c != colour || a != alpha) { colour = c; alpha = a; vid_clear(c, a, flush); }
    uint32_t t = now_ms();
    (void)vid_draw(c, s, flush);
    t = now_ms() - t;
    if (t > slow_ms) slow_ms = t;
    ++frames;
    pump();
    fxh_sleep(1u);                                          /* let the tasks below this one run */
}

/* ---- the module ---- */
static const char *const places[] = {
    "A:\\FENESTRA\\DOOM\\", "B:\\FENESTRA\\DOOM\\", "A:\\DOOM\\", "B:\\DOOM\\", "A:\\", "B:\\",
};
static const char *const names[] = {"DOOM.WAD", "DOOM1.WAD", "DOOMU.WAD", "DOOM2.WAD", "TNT.WAD", "PLUTONIA.WAD", "FREEDOOM1.WAD", "FREEDOOM2.WAD"};
static char wad[64];
static int find_wad(void)
{
    for (uint32_t p = 0; p < sizeof places / sizeof places[0]; ++p)
        for (uint32_t n = 0; n < sizeof names / sizeof names[0]; ++n) {
            (void)fxh_put(fxh_put(wad, places[p]), names[n]);
            int f = fxh_open(wad, HOST_READ);
            if (f >= 0) { (void)fxh_close(f); return 1; }
        }
    return 0;
}
static void play(void)
{
    paused_ms = now_ms(); frames = 0; slow_ms = 0; leaving = 0; held_seen = 0;
    if (!find_wad()) { fxh_row(1, "状态: 未找到 DOOM\\DOOM.WAD"); return; }
    if (!keep_picture()) { free_all(); fxh_row(1, "状态: 屏幕或内存不可用"); return; }
    fxh_log(wad); fxh_log("\r\n");
    vid_clear(colour, alpha, flush);
    take_keys();
    gaps = starts = refused = longest = chunks = loudest = 0; keys->given = 0; last_try = last_pump = now_ms() - 1000u; sound_on = 1;
    int r = doom_run(wad, "A:\\FENESTRA\\DOOM\\");
    uint32_t ran = plat_ms(), run = sound_run, volume = sound_ok ? word(SOUND_VOLUME) : 0u;
    sound_on = 0;
    sound_stop();
    for (uint32_t i = 0; i < 8u; ++i) if (fds[i]) { (void)fxh_close(fds[i] - 1); fds[i] = 0; }
    put_picture_back();
    if (keys->active) wait_released();
    give_keys();
    free_all();
    fxh_log_num("frames ", frames); fxh_log_num("ms ", ran); fxh_log_num("slowest picture ms ", slow_ms); fxh_log_hex("buttons seen ", held_seen);
    fxh_log_num("sound ready ", sound_ok); fxh_log_num("sound started ", starts); fxh_log_num("sound refused ", refused);
    fxh_log_num("sound ring taken ", keys->given); fxh_log_num("sound at the end ", run); fxh_log_num("sound gaps ", gaps);
    fxh_log_num("sound pieces played ", chunks); fxh_log_num("sound loudest ", loudest);
    fxh_log_num("sound longest wait ms ", longest); fxh_log_num("camera volume ", volume);
    fxh_log_save();
    if (r) fxh_rows2(1, "错误: ", doom_error); else fxh_row(1, "状态: 按 OK 开始");
}
static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    int usable = install();
    if (usable) sound_install();
    fxh_row(0, usable ? "开始" : "不可用: 固件不同");
    fxh_row(1, "状态: 按 OK 开始");
    (void)fxh_rows_show();
    uint32_t seen = fxh_presses(0);
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        if (fxh_presses(0) == seen) continue;
        if (usable) play();
        seen = fxh_presses(0);
    }
    if (keys) give_keys();
}
int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "doom", .body = body, .rows = 2u, .title = "DOOM", .stack_bytes = 131072u, .priority = 100u,
                   .extra_names = {"rtos.memory.allocate", "rtos.memory.release"}, .extra_out = {&fw_alloc, &fw_release}};
    return fxh_start(api, exports, &c);
}
