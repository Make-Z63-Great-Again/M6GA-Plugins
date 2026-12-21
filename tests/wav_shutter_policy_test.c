#include "sound_layout.h"
#include "wav_shutter_core.h"
#include "wav_shutter_policy.h"
#include "wav_text.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t make_wav(uint8_t *b, uint32_t rate, uint16_t ch, uint32_t frames)
{
    const uint32_t bytes = frames * ch * 2u;
    memcpy(b, "RIFF", 4u);
    put32(b + 4u, 36u + bytes);
    memcpy(b + 8u, "WAVEfmt ", 8u);
    put32(b + 16u, 16u);
    put16(b + 20u, 1u);
    put16(b + 22u, ch);
    put32(b + 24u, rate);
    put32(b + 28u, rate * ch * 2u);
    put16(b + 32u, (uint16_t)(ch * 2u));
    put16(b + 34u, 16u);
    memcpy(b + 36u, "data", 4u);
    put32(b + 40u, bytes);
    for (uint32_t i = 0u; i < bytes; i += 2u)
        put16(b + 44u + i, (uint16_t)(i * 257u));
    return 44u + bytes;
}

static int u16eq(const uint16_t *a, const uint16_t *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void test_core_and_policy(void)
{
    static uint8_t wav[2048];
    wav_shutter_view view;
    WavShutterPolicy state;
    uint32_t bytes = make_wav(wav, 16000u, 2u, 100u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_OK);
    assert(view.channels == 2u && view.sample_rate_hz == 16000u);
    assert(view.pcm_bytes == 400u && view.duration_ms_floor == 6u);
    assert(wav_shutter_parse(wav, 10u, &view) == WAV_SHUTTER_TRUNCATED);
    assert(view.pcm == NULL);
    wav[0] = 'X';
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_BAD_FORMAT);
    wav[0] = 'R';
    put16(wav + 34u, 8u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_UNSUPPORTED);
    put16(wav + 34u, 16u);
    put16(wav + 22u, 3u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_UNSUPPORTED);
    put16(wav + 22u, 2u);
    put32(wav + 24u, 4000u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_LIMIT);
    put32(wav + 24u, 16000u);
    put32(wav + 40u, 0u);
    put32(wav + 4u, 36u);
    assert(wav_shutter_parse(wav, 44u, &view) == WAV_SHUTTER_EMPTY);

    bytes = make_wav(wav, 8000u, 1u, 80u);
    wav_shutter_policy_init(&state);
    assert(!wav_shutter_policy_select_buffer(&state, 0, 1u, wav, bytes,
                                             sizeof(wav)));
    assert(state.selected == 0u);
    assert(wav_shutter_policy_select_buffer(&state, 1, 1u, wav, bytes,
                                            sizeof(wav)));
    assert(wav_shutter_policy_selected(&state, 1) == 1u);
    assert(state.view.pcm_bytes == 160u && state.view.sample_rate_hz == 8000u);
    assert(wav_shutter_policy_selected(&state, 0) == 0u);
    assert(!wav_shutter_policy_select_buffer(&state, 1, 2u, wav, 12u,
                                             sizeof(wav)));
    assert(state.selected == 0u);
    assert(state.last_result == WAV_SHUTTER_TRUNCATED);
    assert(wav_shutter_policy_select_buffer(&state, 1, 0u, NULL, 0u, 0u));
    wav_shutter_policy_clear(&state);
    assert(state.last_result == WAV_SHUTTER_OK);
}

static void test_layout_and_text(void)
{
    WavShutterLayout layout;
    wav_shutter_layout_default(&layout);
    assert(layout.sound_id == 7u && layout.stock_count == 6u);
    assert(layout.page_id == 0x7008u && layout.option_count == 5u);
    assert(wav_shutter_layout_stock_ok(6u, 0x3be1u, 1u));
    assert(!wav_shutter_layout_stock_ok(6u, 0u, 1u));
    assert(!wav_shutter_layout_stock_ok(5u, 0x3be1u, 1u));
    assert(strcmp(wav_shutter_preset_path(1u), "SND\\SHUT1.WAV") == 0);
    assert(strcmp(wav_shutter_preset_path(4u), "SND\\SHUT4.WAV") == 0);
    assert(wav_shutter_preset_path(0u) == NULL);
    for (uint32_t lang = 0u; lang < 2u; ++lang) {
        uint32_t count = 0u;
        const WavTextEntry *e = wav_text_entries(lang, &count);
        assert(e && count == 18u);
        for (uint32_t i = 0u; i < count; ++i) {
            uint32_t n = 0u;
            assert(e[i].slot == i);
            while (e[i].text[n] && n < 48u) ++n;
            assert(n > 0u && n < 48u);
        }
    }
    uint32_t count = 0u;
    const WavTextEntry *hans = wav_text_entries(0u, &count);
    const WavTextEntry *hant = wav_text_entries(1u, &count);
    assert(u16eq(hans[0].text, u"卡内 WAV 快门声"));
    assert(u16eq(hant[0].text, u"卡內 WAV 快門聲"));
    assert(u16eq(hans[6].text, u"✓ 关闭"));
    assert(u16eq(hant[15].text, u"WAV 4"));
}

int main(void)
{
    test_core_and_policy();
    test_layout_and_text();
    printf("ALL WAV SHUTTER POLICY TESTS PASSED!\n");
    return 0;
}
