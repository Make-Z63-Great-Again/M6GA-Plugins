#include "gyro_status_record.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    GR_TRACE = 0,
    GR_REMOVE,
    GR_OPEN,
    GR_WRITE,
    GR_CLOSE
};

/* The text is made of many small pieces: inlined, they fill 14 KiB. */
#define GR_CALL __attribute__((noinline)) static

typedef struct {
    char *out;
    uint32_t cap, used, line;
    int full;
} Text;

GR_CALL void put(Text *t, const char *text)
{
    while (*text && !t->full) {
        if (t->used + 1u >= t->cap) {
            t->full = 1;
            return;
        }
        t->out[t->used++] = *text++;
    }
}

GR_CALL void put_number(Text *t, const char *name, uint32_t value)
{
    char digits[11];
    uint32_t at = sizeof(digits) - 1u;
    digits[at] = '\0';
    do {
        digits[--at] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    put(t, name);
    put(t, digits + at);
}

GR_CALL void put_hex(Text *t, const char *name, uint32_t value)
{
    char digits[9];
    for (uint32_t i = 0u; i < 8u; ++i)
        digits[i] = "0123456789abcdef"[(value >> (28u - 4u * i)) & 15u];
    digits[8] = '\0';
    put(t, name);
    put(t, digits);
}

/* The result of a step on the card: "-" when it was not tried. */
GR_CALL void put_result(Text *t, const char *name, uint32_t value)
{
    if (value == GYRO_SIDECAR_RESULT_NONE) {
        put(t, name);
        put(t, "-");
    } else if (!value) {
        put(t, name);
        put(t, "ok");
    } else {
        put_hex(t, name, value);
    }
}

/* A name as the camera gave it. Anything that is not plain text becomes '?'. */
GR_CALL void put_path(Text *t, const char *path, uint32_t cap)
{
    char one[2] = { 0, 0 };
    put(t, " ");
    if (!path[0])
        put(t, "(none)");
    for (uint32_t i = 0u; i < cap && path[i]; ++i) {
        one[0] = path[i] >= ' ' && path[i] <= '~' ? path[i] : '?';
        put(t, one);
    }
}

GR_CALL void end_line(Text *t)
{
    put(t, "\r\n");
    if (t->full)
        t->used = t->line;
    t->line = t->used;
}

uint32_t gyro_record_format(char *out, uint32_t cap, const FxZ63GyroTrace *trace,
                            const GyroClipWriter *writer)
{
    Text t = { out, cap, 0u, 0u, 0 };
    if (!out || !cap)
        return 0u;
    put_number(&t, "GYROSTAT 1 time_ms=", trace->now_ms);
    end_line(&t);
    put_number(&t, "port enabled=", trace->enabled);
    put_number(&t, " ready=", trace->app_ready);
    put_number(&t, " route=", trace->route_installed);
    put_number(&t, " armed=", trace->hook_armed);
    put_number(&t, " movie_state=", trace->movie_state);
    put_number(&t, " tick_hz=", trace->tick_hz);
    end_line(&t);
    put_number(&t, "sensor idle=", trace->hook_calls[0]);
    put_number(&t, " starting=", trace->hook_calls[1]);
    put_number(&t, " recording=", trace->hook_calls[2]);
    put_number(&t, " stopping=", trace->hook_calls[3]);
    put_number(&t, " kept=", trace->samples);
    put_number(&t, " lost=", trace->ring_dropped);
    end_line(&t);
    put_number(&t, "clips ended=", writer->ended);
    put_number(&t, " with_samples=", writer->clips_seen);
    put_number(&t, " with_name=", writer->paths_seen);
    put_number(&t, " saved=", writer->clips_done);
    end_line(&t);
    uint32_t n = writer->ended;
    for (uint32_t i = n > GYRO_WRITER_HISTORY ? n - GYRO_WRITER_HISTORY : 0u;
         i < n; ++i) {
        const GyroClipNote *clip = &writer->history[i % GYRO_WRITER_HISTORY];
        put_number(&t, "clip ", i + 1u);
        put_number(&t, " samples=", clip->samples);
        put_number(&t, " lost=", clip->dropped);
        put_number(&t, " rows=", clip->rows);
        put_number(&t, " span_ms=", clip->span_ms);
        put_number(&t, " per_s=", clip->rows < 2u || !clip->span_ms ? 0u :
                   (uint32_t)(((uint64_t)(clip->rows - 1u) * 1000u + clip->span_ms / 2u) /
                              clip->span_ms));
        put_result(&t, " open=", clip->results.open_rc);
        put_result(&t, " write=", clip->results.write_rc);
        put_result(&t, " close=", clip->results.close_rc);
        put_result(&t, " rename=", clip->results.commit_rc);
        put_path(&t, clip->path, sizeof(clip->path));
        end_line(&t);
    }
    n = trace->open_count;
    put_number(&t, "opens ", n);
    end_line(&t);
    for (uint32_t i = n > FX_Z63_GYRO_TRACE_OPENS ? n - FX_Z63_GYRO_TRACE_OPENS : 0u;
         i < n; ++i) {
        const FxZ63GyroTraceOpen *open = &trace->opens[i % FX_Z63_GYRO_TRACE_OPENS];
        put_number(&t, "open ms=", open->ms);
        put_number(&t, " state=", open->state);
        put_hex(&t, " flags=", open->flags);
        put_hex(&t, " result=", open->result);
        put_number(&t, " new=", open->kind & FX_Z63_GYRO_OPEN_NEW ? 1u : 0u);
        put_number(&t, " stream=", open->kind & FX_Z63_GYRO_OPEN_STREAM ? 1u : 0u);
        put_number(&t, " named=", open->kind & FX_Z63_GYRO_OPEN_NAMED ? 1u : 0u);
        put(&t, " open_ms=");
        if (open->kind & FX_Z63_GYRO_OPEN_CLOSED)
            put_number(&t, "", open->kind >> FX_Z63_GYRO_OPEN_MS_SHIFT);
        else
            put(&t, "-");
        put_path(&t, open->path, sizeof(open->path));
        end_line(&t);
    }
    n = trace->state_count;
    put_number(&t, "states ", n);
    end_line(&t);
    for (uint32_t i = n > FX_Z63_GYRO_TRACE_STATES ? n - FX_Z63_GYRO_TRACE_STATES : 0u;
         i < n; ++i) {
        const FxZ63GyroTraceState *state = &trace->states[i % FX_Z63_GYRO_TRACE_STATES];
        put_number(&t, "state ms=", state->ms);
        put_number(&t, " now=", state->state);
        end_line(&t);
    }
    out[t.used] = '\0';
    return t.used;
}

void gyro_record_reset(GyroStatusRecord *r)
{
    memset(r, 0, sizeof(*r));
}

int gyro_record_busy(const GyroStatusRecord *r)
{
    return r->step != GR_TRACE;
}

void gyro_record_abandon(GyroStatusRecord *r)
{
    r->step = GR_TRACE;
    r->written = 0u;
    r->retry_at = 0u;
}

int gyro_record_submit(GyroStatusRecord *r, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding)
{
    if (r->off || api->time_ms < r->retry_at)
        return 0;
    switch (r->step) {
    case GR_TRACE:
        return fx_sdk_z63_gyro_trace(client, api, binding) == FX_OK;
    case GR_REMOVE:
        return fx_sdk_z63_gyro_file_remove(client, api, binding,
                                           GYRO_RECORD_PATH) == FX_OK;
    case GR_OPEN:
        return fx_sdk_z63_gyro_file_open(client, api, binding, GYRO_RECORD_PATH,
                                         0x302u, 0u) == FX_OK;
    case GR_WRITE:
        r->sending = r->length - r->sent;
        if (r->sending > FX_Z63_GYRO_WRITE_BYTES)
            r->sending = FX_Z63_GYRO_WRITE_BYTES;
        return fx_sdk_z63_gyro_file_write(client, api, binding, r->fd,
                                          r->text + r->sent, r->sending) == FX_OK;
    default:
        return fx_sdk_z63_gyro_file_close(client, api, binding,
                                          FX_Z63_GYRO_HANDLE_ANY) == FX_OK;
    }
}

/* One try is over. A card that keeps refusing is left alone. */
static void end_try(GyroStatusRecord *r, const FxServiceModule *api)
{
    r->step = GR_TRACE;
    r->retry_at = api->time_ms + GYRO_RECORD_POLL_MS;
    if (r->bad) {
        if (++r->failures >= GYRO_RECORD_TRIES)
            r->off = 1u;
        return;
    }
    r->failures = 0u;
    r->written = 1u;
    r->revision = r->new_revision;
    r->clips = r->new_clips;
}

static void take_trace(GyroStatusRecord *r, const FxServiceModule *api,
                       const GyroClipWriter *writer, const FxServiceReply *reply)
{
    FxZ63GyroTrace trace;
    r->retry_at = api->time_ms + GYRO_RECORD_POLL_MS;
    if (reply->result == (uint32_t)FX_ARGUMENT) {
        r->off = 1u;    /* an older Port */
        return;
    }
    if (reply->result != FX_OK || reply->bytes != (uint32_t)sizeof(trace))
        return;
    memcpy(&trace, reply->data, sizeof(trace));
    if (trace.movie_state != 0u ||
        (r->written && r->revision == trace.revision && r->clips == writer->ended + writer->late_done))
        return;
    r->new_revision = trace.revision;
    r->new_clips = writer->ended + writer->late_done;
    r->length = gyro_record_format(r->text, sizeof(r->text), &trace, writer);
    r->sent = 0u;
    r->bad = 0u;
    r->retry_at = 0u;
    r->step = GR_REMOVE;
}

void gyro_record_reply(GyroStatusRecord *r, const FxServiceModule *api,
                       const GyroClipWriter *writer, const FxServiceReply *reply)
{
    uint32_t value = (uint32_t)reply->value[0];
    if (r->step == GR_TRACE) {
        take_trace(r, api, writer, reply);
        return;
    }
    if (reply->result == (uint32_t)FX_BUSY &&
        r->busy_tries < GYRO_WRITER_BUSY_TRIES) {
        ++r->busy_tries;
        r->retry_at = api->time_ms + GYRO_WRITER_BUSY_MS;
        return;
    }
    r->busy_tries = 0u;
    switch (r->step) {
    case GR_REMOVE:     /* there may be none */
        r->step = GR_OPEN;
        return;
    case GR_OPEN:
        if (reply->result != FX_OK || (int32_t)value < 0) {
            r->bad = 1u;
            end_try(r, api);
            return;
        }
        r->fd = value;
        r->step = GR_WRITE;
        return;
    case GR_WRITE:
        if (reply->result != FX_OK || value) {
            r->bad = 1u;
            r->step = GR_CLOSE;
            return;
        }
        r->sent += r->sending;
        if (r->sent >= r->length)
            r->step = GR_CLOSE;
        return;
    default:
        if (reply->result != FX_OK || value)
            r->bad = 1u;
        end_try(r, api);
        return;
    }
}
