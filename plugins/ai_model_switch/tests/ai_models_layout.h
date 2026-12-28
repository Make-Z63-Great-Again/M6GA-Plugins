/* Synthetic host-only table; never shipped or used for a real model. */
#ifdef FX_FREESTANDING
#error "Synthetic AI models are for host tests only"
#endif
static const FxZ63AiSpec k_ai_specs[FX_Z63_AI_SLOT_COUNT] = {
    {UINT64_C(0x1000), 0u, 700u, 0x10u, 0x100u, 1u, 2u, 0u, 0u, 0u, 0u},
    {UINT64_C(0x2000), 1u, 740u, 0x10u, 0x100u, 3u, 4u, 0u, 0u, 0u, 0u},
#ifdef TEST_BIRDFIND
    {UINT64_C(0x3000), 2u, 744u, 0x10u, 0x100u, 5u, 0u, 7u, 0u, 0u, 0u},
#else
    {UINT64_C(0x3000), 2u, 744u, 0x10u, 0x100u, 5u, 6u, 7u, 8u, 9u, 0u},
#endif
    {UINT64_C(0x4000), 3u, 750u, 0x10u, 0x100u, 10u, 11u, 0u, 0u, 0u, 0u},
    {UINT64_C(0x5000), 4u, 754u, 0x10u, 0x100u, 12u, 13u, 0u, 0u, 0u, 0u}
};
static const AiVariantFile k_ai_variant_files[] = {
    {0u, 1u, 700u, 2u, "P700.BIN", "TEST700.BIN"},
    {1u, 1u, 740u, 4u, "P740.BIN", "TEST740.BIN"},
#ifdef TEST_BIRDFIND
    {2u, 3u, 3u, 7u, "BIRDFIND.BIN", ""},
#else
    {2u, 2u, 2u, 6u, "P744_V2.BIN", "TEST744.BIN"},
    {2u, 3u, 3u, 7u, "P744_V3.BIN", "TEST744.BIN"},
    {2u, 4u, 3u, 8u, "P744_V3CAL.BIN", "TEST744.BIN"},
    {2u, 5u, 4u, 9u, "P744_V4.BIN", "TEST744.BIN"},
#endif
    {3u, 1u, 750u, 11u, "P750.BIN", "TEST750.BIN"},
    {4u, 1u, 754u, 13u, "P754.BIN", "TEST754.BIN"}
};
