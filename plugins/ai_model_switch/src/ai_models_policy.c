#include "ai_models_policy.h"
#include "ai_models_layout.h"

static void copy_bytes(void *dst, const void *src, uint32_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < bytes; ++i) d[i] = s[i];
}

int ai_subject_slot(uint32_t subject)
{
    switch (subject) {
    case FX_Z63_AI_PEOPLE: return (int)FX_Z63_AI_SLOT_PEOPLE;
    case FX_Z63_AI_ANIMAL: return (int)FX_Z63_AI_SLOT_ANIMAL;
    case FX_Z63_AI_BIRD: return (int)FX_Z63_AI_SLOT_BIRD;
    case FX_Z63_AI_VEHICLE: return (int)FX_Z63_AI_SLOT_VEHICLE;
    case FX_Z63_AI_AIRPLANE: return (int)FX_Z63_AI_SLOT_AIRPLANE;
    default: return -1;
    }
}

const char *ai_subject_label(uint32_t subject)
{
    static const char *const labels[FX_Z63_AI_SUBJECT_COUNT] = {
        "自动", "人物", "动物", "鸟类", "车辆", "飞机", "关闭"
    };
    return subject < FX_Z63_AI_SUBJECT_COUNT ? labels[subject] : labels[FX_Z63_AI_OFF];
}

int ai_variant_valid(uint32_t slot, uint32_t variant)
{
    if (slot >= FX_Z63_AI_SLOT_COUNT || variant >= FX_Z63_AI_VARIANT_COUNT) return 0;
    if (slot == FX_Z63_AI_SLOT_BIRD)
        return variant == FX_Z63_AI_VARIANT_STOCK ||
               (variant >= FX_Z63_AI_VARIANT_BIRD_V2 &&
                variant <= FX_Z63_AI_VARIANT_BIRD_V4);
    return variant == FX_Z63_AI_VARIANT_STOCK ||
           variant == FX_Z63_AI_VARIANT_OPT;
}

uint32_t ai_next_variant(uint32_t slot, uint32_t current)
{
    if (slot == FX_Z63_AI_SLOT_BIRD) {
        if (current == FX_Z63_AI_VARIANT_STOCK) return FX_Z63_AI_VARIANT_BIRD_V2;
        if (current < FX_Z63_AI_VARIANT_BIRD_V4) return current + 1u;
        return FX_Z63_AI_VARIANT_STOCK;
    }
    return current == FX_Z63_AI_VARIANT_STOCK ? FX_Z63_AI_VARIANT_OPT
                                               : FX_Z63_AI_VARIANT_STOCK;
}

uint32_t ai_classify_slot_crc(const FxZ63AiSpec *spec, uint32_t crc)
{
    if (!spec)
        return FX_Z63_AI_VARIANT_COUNT;
    if (crc == spec->stock_crc)
        return FX_Z63_AI_VARIANT_STOCK;
    if (spec->slot == FX_Z63_AI_SLOT_BIRD) {
        if (crc == spec->opt_crc) return FX_Z63_AI_VARIANT_BIRD_V2;
        if (crc == spec->alt_crc) return FX_Z63_AI_VARIANT_BIRD_V3;
        if (crc == spec->v3_cal_crc) return FX_Z63_AI_VARIANT_BIRD_V3_CAL;
        if (crc == spec->v4_crc) return FX_Z63_AI_VARIANT_BIRD_V4;
        return FX_Z63_AI_VARIANT_COUNT;
    }
    return crc == spec->opt_crc ? FX_Z63_AI_VARIANT_OPT
                                : FX_Z63_AI_VARIANT_COUNT;
}

const FxZ63AiSpec *ai_spec(uint32_t slot)
{
    return slot < FX_Z63_AI_SLOT_COUNT ? &k_ai_specs[slot] : 0;
}

void ai_copy_specs(FxZ63AiSpec out[FX_Z63_AI_SLOT_COUNT])
{
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        copy_bytes(&out[i], &k_ai_specs[i], (uint32_t)sizeof(FxZ63AiSpec));
}

static const AiVariantFile *find_file(uint32_t slot, uint32_t variant)
{
    for (uint32_t i = 0u; i < sizeof(k_ai_variant_files) / sizeof(k_ai_variant_files[0]); ++i)
        if (k_ai_variant_files[i].slot == slot && k_ai_variant_files[i].variant == variant)
            return &k_ai_variant_files[i];
    return 0;
}

static void append_path(char out[64], const char *prefix, const char *name)
{
    uint32_t n = 0u;
    while (prefix && prefix[n] && n + 1u < 64u) { out[n] = prefix[n]; ++n; }
    while (name && *name && n + 1u < 64u) out[n++] = *name++;
    out[n] = '\0';
}

int ai_build_apply(FxZ63AiApply *out, uint32_t slot, uint32_t variant, int legacy)
{
    static const char prefix[] = "A:\\FENESTRA\\MODELS\\";
    const FxZ63AiSpec *spec = ai_spec(slot);
    const AiVariantFile *file = find_file(slot, variant);
    if (!out || !spec || !file || !ai_variant_valid(slot, variant) ||
        variant == FX_Z63_AI_VARIANT_STOCK)
        return 0;
    uint8_t *raw = (uint8_t *)out;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) raw[i] = 0u;
    copy_bytes(&out->spec, spec, (uint32_t)sizeof(*spec));
    out->variant = variant;
    out->version = file->version;
    out->payload_crc = file->payload_crc;
    append_path(out->path, prefix, legacy ? file->legacy : file->file);
    return 1;
}
