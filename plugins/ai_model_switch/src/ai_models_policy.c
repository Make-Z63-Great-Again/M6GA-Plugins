#include "ai_models_policy.h"
#if __has_include("ai_models_layout.h")
#define AI_MODELS_LAYOUT_PRESENT 1
#include "ai_models_layout.h"
#define AI_VARIANT_FILE_COUNT (sizeof(k_ai_variant_files) / sizeof(k_ai_variant_files[0]))
#else
#define AI_MODELS_LAYOUT_PRESENT 0
/* Fail-closed placeholder when the locally generated layout header is absent. */
static const FxZ63AiSpec k_ai_specs[FX_Z63_AI_SLOT_COUNT] = {{0}};
static const AiVariantFile k_ai_variant_files[1] = {{0}};
#define AI_VARIANT_FILE_COUNT 0u
#endif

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

int ai_uses_birdfind(void)
{
    return AI_VARIANT_FILE_COUNT == FX_Z63_AI_SLOT_COUNT;
}

/* Native choice zero restores stock. Remaining choices follow the verified table. */
const AiVariantFile *ai_model_choice(uint32_t index)
{
    return index && index <= AI_VARIANT_FILE_COUNT ? &k_ai_variant_files[index - 1u] : 0;
}

int ai_models_layout_present(void)
{
    if (!AI_MODELS_LAYOUT_PRESENT || (!ai_uses_birdfind() && AI_VARIANT_FILE_COUNT != 8u)) return 0;
    for (uint32_t i = 0; i < FX_Z63_AI_SLOT_COUNT; ++i) {
        const FxZ63AiSpec *s = &k_ai_specs[i];
        if (s->slot != i || !s->stock_va || !s->model_id || !s->hoff || !s->plen ||
            !s->stock_crc || s->reserved) return 0;
        if (ai_uses_birdfind()) {
            const AiVariantFile *file = &k_ai_variant_files[i];
            const int bird = i == FX_Z63_AI_SLOT_BIRD;
            if (file->slot != i || !file->payload_crc ||
                file->variant != (bird ? FX_Z63_AI_VARIANT_BIRD_V3 : FX_Z63_AI_VARIANT_OPT) ||
                file->payload_crc != (bird ? s->alt_crc : s->opt_crc) ||
                (bird && (s->opt_crc || s->v3_cal_crc || s->v4_crc))) return 0;
        } else if (!s->opt_crc || (i == FX_Z63_AI_SLOT_BIRD &&
                   (!s->alt_crc || !s->v3_cal_crc || !s->v4_crc))) return 0;
    }
    return 1;
}

int ai_drive_valid(char drive)
{
    if (drive == 'A' || drive == 'a') return 'A';
    if (drive == 'B' || drive == 'b') return 'B';
    return 0;
}

int ai_model_path_ok(const char *path)
{
    static const char suffix[] = ":\\FENESTRA\\MODELS\\";
    const uint32_t sl = (uint32_t)(sizeof(suffix) - 1u);
    const uint32_t pl = 1u + sl;
    uint32_t n = pl;
    if (!path || !ai_drive_valid(path[0])) return 0;
    for (uint32_t i = 0u; i < sl; ++i)
        if (path[1u + i] != suffix[i]) return 0;
    while (n < 64u && path[n] != '.') {
        const char c = path[n];
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_') return 0;
        ++n;
    }
    return n > pl && n + 5u <= 64u && path[n + 1u] == 'B' && path[n + 2u] == 'I' &&
           path[n + 3u] == 'N' && !path[n + 4u];
}

const char *ai_subject_label(uint32_t subject)
{
    static const char *const labels[FX_Z63_AI_SUBJECT_COUNT] = {
        "自动", "人物", "动物", "鸟类", "车辆", "飞机", "关闭"
    };
    return subject < FX_Z63_AI_SUBJECT_COUNT ? labels[subject] : labels[FX_Z63_AI_OFF];
}

const char *ai_slot_status_prefix(uint32_t slot)
{
    switch (slot) {
    case FX_Z63_AI_SLOT_PEOPLE: return "人物";
    case FX_Z63_AI_SLOT_ANIMAL: return "动物";
    case FX_Z63_AI_SLOT_BIRD: return "鸟类";
    case FX_Z63_AI_SLOT_VEHICLE: return "车辆";
    case FX_Z63_AI_SLOT_AIRPLANE: return "飞机(754)";
    default: return "未知主体";
    }
}

const char *ai_slot_unavailable_hint(uint32_t slot)
{
    if (!AI_MODELS_LAYOUT_PRESENT)
        return "未内置布局表，无法切换模型";
    if (slot == FX_Z63_AI_SLOT_AIRPLANE)
        return "飞机(754)模型不可用，保留原厂";
    return "模型不可用，保留原厂";
}

int ai_variant_valid(uint32_t slot, uint32_t variant)
{
    if (slot >= FX_Z63_AI_SLOT_COUNT || variant >= FX_Z63_AI_VARIANT_COUNT) return 0;
    if (slot == FX_Z63_AI_SLOT_BIRD && ai_uses_birdfind())
        return variant == FX_Z63_AI_VARIANT_STOCK || variant == FX_Z63_AI_VARIANT_BIRD_V3;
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
        if (ai_uses_birdfind()) return current == FX_Z63_AI_VARIANT_STOCK
            ? FX_Z63_AI_VARIANT_BIRD_V3 : FX_Z63_AI_VARIANT_STOCK;
        if (current == FX_Z63_AI_VARIANT_STOCK) return FX_Z63_AI_VARIANT_BIRD_V2;
        if (current < FX_Z63_AI_VARIANT_BIRD_V4) return current + 1u;
        return FX_Z63_AI_VARIANT_STOCK;
    }
    return current == FX_Z63_AI_VARIANT_STOCK ? FX_Z63_AI_VARIANT_OPT
                                               : FX_Z63_AI_VARIANT_STOCK;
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
    for (uint32_t i = 0u; i < AI_VARIANT_FILE_COUNT; ++i)
        if (k_ai_variant_files[i].slot == slot && k_ai_variant_files[i].variant == variant)
            return &k_ai_variant_files[i];
    return 0;
}

static int append_path(char out[64], const char *prefix, const char *name)
{
    uint32_t n = 0u;
    while (prefix && prefix[n] && n + 1u < 64u) { out[n] = prefix[n]; ++n; }
    while (name && *name && n + 1u < 64u) out[n++] = *name++;
    out[n] = '\0';
    return !*name;
}

int ai_build_apply_on_drive(FxZ63AiApply *out, uint32_t slot, uint32_t variant,
                            int legacy, char drive)
{
    char prefix[] = "A:\\FENESTRA\\MODELS\\";
    int normalized = ai_drive_valid(drive);
    const FxZ63AiSpec *spec = ai_spec(slot);
    const AiVariantFile *file = find_file(slot, variant);
    if (!out || !normalized || !ai_models_layout_present() || !spec || !file ||
        !ai_variant_valid(slot, variant) || variant == FX_Z63_AI_VARIANT_STOCK)
        return 0;
    const char *name = legacy ? file->legacy : file->file;
    if (!name || !name[0])
        return 0;
    uint8_t *raw = (uint8_t *)out;
    for (uint32_t i = 0u; i < sizeof(*out); ++i) raw[i] = 0u;
    prefix[0] = (char)normalized;
    copy_bytes(&out->spec, spec, (uint32_t)sizeof(*spec));
    out->variant = variant;
    out->version = file->version;
    out->payload_crc = file->payload_crc;
    if (!append_path(out->path, prefix, name) || !ai_model_path_ok(out->path)) {
        out->path[0] = '\0';
        return 0;
    }
    return 1;
}

int ai_build_apply(FxZ63AiApply *out, uint32_t slot, uint32_t variant, int legacy)
{
    return ai_build_apply_on_drive(out, slot, variant, legacy, 'A');
}
