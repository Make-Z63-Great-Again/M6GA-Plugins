/* Host stand-in for the generated fn3_layout.h: the same tables with one
 * invented entry each, so that module.c can run against a small fake memory. */
#define FN3_HOOK UINT64_C(0x104)
#define FN3_HOOK_STOCK 0x11111111u
#define FN3_HOOK_PREV_WORD 0x22222222u
#define FN3_REPORT_CAVE UINT64_C(0x200)
static const uint8_t fn3_fake_blob[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
static const struct fn3_native_blob fn3_native_blobs[] = {
    {0x300u, fn3_fake_blob, 8u},
};
static const struct fn3_patch fn3_native_patches[] = {
    {0x400u, 0x33333333u, 0x44444444u},
};
static const struct fn3_patch fn3_native_entry[] = {
    {0x410u, 0x55555555u, 0x66666666u},
};
static const struct fn3_native_page fn3_native_pages[] = {
    {0x500u, 0x700u, 0x710u, 3u, 0x720u, 0x730u, 4u},
};
static const struct fn3_native_window fn3_native_windows[] = {
    {0x600u, 0x77777777u, 9u},
};
