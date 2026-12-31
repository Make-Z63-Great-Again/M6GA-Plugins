/* The v3 row handle must survive a transient unregister failure. */
#include <assert.h>
#include <stdint.h>

#define static
#include "../src/common/fxphoto.c"
#undef static

static unsigned unregister_calls;

int fxh_stopping(void) { return 0; }
void fxh_sleep(uint32_t ms) { assert(ms == 20u); }
uint32_t fxh_ms(void) { return 0u; }
int fxh_wait_ui(uint32_t ms) { (void)ms; return 1; }
int fxh_gate_enabled(void) { return 1; }
uint32_t fxh_presses(uint32_t row) { (void)row; return 0u; }
int fxh_load(const char *path, void *buf, uint32_t cap)
{ (void)path; (void)buf; (void)cap; return -1; }
int fxh_save(const char *path, const void *buf, uint32_t len)
{ (void)path; (void)buf; (void)len; return -1; }
void fxh_row(uint32_t row, const char *text) { (void)row; (void)text; }
void fxh_rows2(uint32_t row, const char *a, const char *b)
{ (void)row; (void)a; (void)b; }
int fxh_rows_show(void) { return 1; }
void fxh_log_clear(void) {}
void fxh_log(const char *text) { (void)text; }
void fxh_log_save(void) {}
char *fxh_put(char *out, const char *text)
{ (void)text; return out; }
char *fxh_num(char *out, uint64_t value)
{ (void)value; return out; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding)
{
    assert(name && version == 1u);
    *binding = 7u;
    return FX_OK;
}

FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                 uint32_t bytes, const FxServiceReply **reply)
{
    static FxServiceReply answer;
    (void)reply;
    assert(binding == 7u);
    if (operation == FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW)) {
        assert(bytes == sizeof(FxZ63Menu3Insert));
        answer.value[0] = 99u;
        if (reply) *reply = &answer;
        return FX_OK;
    }
    if (operation == FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER)) {
        assert(bytes == 4u && data);
        assert(*(const uint32_t *)data == 99u);
        ++unregister_calls;
        return unregister_calls == 1u ? FX_BUSY : FX_OK;
    }
    assert(0);
    return FX_ARGUMENT;
}

int main(void)
{
    m3_open_rows();
    assert(m3_port == 7u && m3_h[0] == 99u);
    assert(m3_close_rows() && unregister_calls == 2u);
    assert(m3_port == 0u && m3_h[0] == 0u);
    return 0;
}
