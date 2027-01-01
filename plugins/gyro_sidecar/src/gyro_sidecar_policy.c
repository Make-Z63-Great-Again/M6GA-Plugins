#include "gyro_sidecar_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

/*
 * Status strings are UTF-8 byte sequences matching the WLM status page:
 * "陀螺仪状态不可用", "写入错误 ", "录制中 ", "已导出 ", " 段，本段 ".
 * Escaped bytes keep this pure C source independent of compiler codepages.
 */
#define GYRO_TEXT_UNAVAILABLE \
    "\xe9\x99\x80\xe8\x9e\xba\xe4\xbb\xaa\xe7\x8a\xb6\xe6\x80\x81" \
    "\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8"
#define GYRO_TEXT_WRITE_ERROR_PREFIX \
    "\xe5\x86\x99\xe5\x85\xa5\xe9\x94\x99\xe8\xaf\xaf "
#define GYRO_TEXT_RECORDING_PREFIX \
    "\xe5\xbd\x95\xe5\x88\xb6\xe4\xb8\xad "
#define GYRO_TEXT_EXPORTED_PREFIX \
    "\xe5\xb7\xb2\xe5\xaf\xbc\xe5\x87\xba "
#define GYRO_TEXT_CLIP_SEPARATOR \
    " \xe6\xae\xb5\xef\xbc\x8c\xe6\x9c\xac\xe6\xae\xb5 "

static int append_char(char *out, size_t cap, size_t *pos, char value)
{
    if (*pos + 1u >= cap)
        return 0;
    out[(*pos)++] = value;
    return 1;
}

static int append_str(char *out, size_t cap, size_t *pos, const char *text)
{
    while (*text) {
        if (!append_char(out, cap, pos, *text++))
            return 0;
    }
    return 1;
}

static int append_u32(char *out, size_t cap, size_t *pos, uint32_t value)
{
    char digits[10];
    uint32_t count = 0u;
    do {
        digits[count++] = (char)('0' + (int)(value % 10u));
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count != 0u) {
        if (!append_char(out, cap, pos, digits[--count]))
            return 0;
    }
    return 1;
}

static int append_u64(char *out, size_t cap, size_t *pos, uint64_t value)
{
    char digits[20];
    uint32_t count = 0u;
    do {
        digits[count++] = (char)('0' + (int)(value % 10u));
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count != 0u) {
        if (!append_char(out, cap, pos, digits[--count]))
            return 0;
    }
    return 1;
}

static int append_i16(char *out, size_t cap, size_t *pos, int16_t value)
{
    uint32_t magnitude;
    if (value < 0) {
        if (!append_char(out, cap, pos, '-'))
            return 0;
        magnitude = (uint32_t)(-(int32_t)value);
    } else {
        magnitude = (uint32_t)value;
    }
    return append_u32(out, cap, pos, magnitude);
}

int gyro_sidecar_movie_file(const char *path)
{
    uint32_t length = 0u;
    if (!path)
        return 0;
    while (length < GYRO_SIDECAR_MOVIE_PATH_MAX && path[length]) {
        if ((path[length] == '/' || path[length] == '\\') && length >= 2u &&
            path[length - 1u] == '.' && path[length - 2u] == '.' &&
            (length == 2u || path[length - 3u] == '/' || path[length - 3u] == '\\'))
            return 0;
        ++length;
    }
    if (length < 12u || length >= GYRO_SIDECAR_MOVIE_PATH_MAX)
        return 0;
    const char *ext = path + length - 4u;
    int mov = ext[0] == '.' &&
              (ext[1] | 0x20) == 'm' &&
              (ext[2] | 0x20) == 'o' &&
              (ext[3] | 0x20) == 'v';
    int temporary = ext[0] == '.' && ext[1] == '~' &&
                    ((ext[2] == 'O' && ext[3] == 'V') ||
                     (ext[2] == 'E' && ext[3] == 'V') ||
                     (ext[2] == 'P' && ext[3] == '4'));
    int nev = ext[0] == '.' && (ext[1] | 0x20) == 'n' &&
              (ext[2] | 0x20) == 'e' && (ext[3] | 0x20) == 'v';
    int mp4 = ext[0] == '.' && (ext[1] | 0x20) == 'm' &&
              (ext[2] | 0x20) == 'p' && ext[3] == '4';
    return mov || nev || mp4 || temporary;
}

int gyro_sidecar_derive_path(const char *video_path, char *out, size_t out_cap)
{
    if (!video_path || !out || out_cap == 0u)
        return 0;
    uint32_t length = 0u;
    while (video_path[length] && length < GYRO_SIDECAR_PATH_MAX - 6u)
        ++length;
    if (video_path[length])
        return 0;
    uint32_t slash = 0u;
    for (uint32_t i = 0u; i < length; ++i) {
        if (video_path[i] == '\\' || video_path[i] == '/')
            slash = i + 1u;
    }
    if (length <= slash || length - slash >= GYRO_SIDECAR_STEM_MAX)
        return 0;
    uint32_t stem = length;
    while (stem > slash && video_path[stem] != '.')
        --stem;
    if (stem <= slash)
        return 0;
    size_t needed = (size_t)stem + 6u;
    if (out_cap < needed)
        return 0;
    for (uint32_t i = 0u; i < stem; ++i)
        out[i] = video_path[i];
    out[stem] = '.';
    out[stem + 1u] = 'g';
    out[stem + 2u] = 'c';
    out[stem + 3u] = 's';
    out[stem + 4u] = 'v';
    out[stem + 5u] = '\0';
    return 1;
}

int gyro_sidecar_make_temp_path(const char *path, char *out, size_t out_cap)
{
    if (!path || !out || out_cap == 0u)
        return 0;
    uint32_t length = 0u;
    while (path[length] && length + 1u < GYRO_SIDECAR_PATH_MAX)
        ++length;
    if (path[length] || length < 5u)
        return 0;
    if (path[length - 5u] != '.' ||
        (path[length - 4u] | 0x20) != 'g' ||
        (path[length - 3u] | 0x20) != 'c' ||
        (path[length - 2u] | 0x20) != 's' ||
        (path[length - 1u] | 0x20) != 'v')
        return 0;
    size_t needed = (size_t)length;
    if (out_cap < needed)
        return 0;
    memmove(out, path, needed);
    out[length - 5u] = '.';
    out[length - 4u] = 't';
    out[length - 3u] = 'm';
    out[length - 2u] = 'p';
    out[length - 1u] = '\0';
    return 1;
}

int gyro_sidecar_format_row(char *out, size_t cap, uint64_t ticks,
                            const int16_t v[6])
{
    if (!out || cap == 0u || !v)
        return -1;
    out[0] = '\0';
    size_t pos = 0u;
    if (!append_u64(out, cap, &pos, ticks)) {
        out[0] = '\0';
        return -1;
    }
    for (uint32_t axis = 0u; axis < 3u; ++axis) {
        if (!append_char(out, cap, &pos, ',') ||
            !append_i16(out, cap, &pos, v[axis])) {
            out[0] = '\0';
            return -1;
        }
    }
    if (!append_char(out, cap, &pos, '\n')) {
        out[0] = '\0';
        return -1;
    }
    out[pos] = '\0';
    return (int)pos;
}

static int append_hex32(char *out, size_t cap, size_t *pos, uint32_t value)
{
    static const char hex[] = "0123456789abcdef";
    char digits[8];
    uint32_t count = 0u;
    do {
        digits[count++] = hex[value & 0xfu];
        value >>= 4;
    } while (value && count < sizeof(digits));
    while (count != 0u) {
        if (!append_char(out, cap, pos, digits[--count]))
            return 0;
    }
    return 1;
}

static int append_ppb(char *out, size_t cap, size_t *pos, uint32_t ppb)
{
    uint32_t whole = ppb / 1000000000u;
    uint32_t frac = ppb % 1000000000u;
    if (!append_u32(out, cap, pos, whole))
        return 0;
    if (frac == 0u)
        return 1;
    char digits[9];
    for (int i = 8; i >= 0; --i) {
        digits[i] = (char)('0' + (int)(frac % 10u));
        frac /= 10u;
    }
    uint32_t keep = 9u;
    while (keep > 1u && digits[keep - 1u] == '0')
        --keep;
    if (!append_char(out, cap, pos, '.'))
        return 0;
    for (uint32_t i = 0u; i < keep; ++i) {
        if (!append_char(out, cap, pos, digits[i]))
            return 0;
    }
    return 1;
}

static int append_packets(char *out, size_t cap, size_t *pos, const gyro_packet_stats *s)
{
    if (!append_str(out, cap, pos, "# fresh_matches,") || !append_u32(out, cap, pos, s->fresh) ||
        !append_str(out, cap, pos, "\n# repeated_packets,") || !append_u32(out, cap, pos, s->repeated) ||
        !append_str(out, cap, pos, "\n# usable_history_points,") || !append_u32(out, cap, pos, s->points) ||
        !append_str(out, cap, pos, "\n# unclassified_primary,") || !append_u32(out, cap, pos, s->unknown) ||
        !append_str(out, cap, pos, "\n# matched_packet_hz,")) return 0;
    if (s->incomplete || s->unknown || s->fresh < 2u || s->last <= s->first)
        return append_str(out, cap, pos, "unknown\n");
    /* Packet stamps are in microseconds, not the EVR observation tick domain. */
    uint64_t span = s->last - s->first;
    uint64_t mhz = ((s->fresh - 1u) * UINT64_C(1000000000) + span / 2u) / span;
    return append_u64(out, cap, pos, mhz / 1000u) && append_char(out, cap, pos, '.') &&
        append_char(out, cap, pos, (char)('0' + mhz / 100u % 10u)) &&
        append_char(out, cap, pos, (char)('0' + mhz / 10u % 10u)) &&
        append_char(out, cap, pos, (char)('0' + mhz % 10u)) && append_char(out, cap, pos, '\n');
}

static int append_i32(char *out, size_t cap, size_t *pos, int32_t value)
{
    if (value < 0) {
        if (!append_char(out, cap, pos, '-')) return 0;
        value = value == INT32_MIN ? INT32_MAX : -value;
    }
    return append_u32(out, cap, pos, (uint32_t)value);
}

static int append_ibis(char *out, size_t cap, size_t *pos, const ibis_observer *observer)
{
    return append_str(out, cap, pos, "# ibis_observer,") &&
        append_str(out, cap, pos, ibis_observer_status(observer)) &&
        append_str(out, cap, pos, "\n# ibis_bias_internal,") &&
        append_i32(out, cap, pos, observer->bias[0]) && append_char(out, cap, pos, ',') &&
        append_i32(out, cap, pos, observer->bias[1]) && append_char(out, cap, pos, ',') &&
        append_i32(out, cap, pos, observer->bias[2]) &&
        append_str(out, cap, pos, "\n# ibis_control,read_only\n# ibis_feedback,unavailable\n# ibis_fallback,") &&
        append_str(out, cap, pos, ibis_observer_fallback(observer)) &&
        append_char(out, cap, pos, '\n');
}

int gyro_sidecar_format_header_ex(char *out, size_t cap,
                                  const gyro_sidecar_header_meta *meta)
{
    if (!out || cap == 0u || !meta)
        return -1;
    out[0] = '\0';
    if (meta->tick_hz == 0u && meta->tscale_fs == 0u)
        return -1;
    static const char prefix[] =
        "GYROFLOW IMU LOG\nversion,1.3\nid,Nikon_Z6III_Fenestra\n"
        "orientation,XYZ\ngscale,";
    uint32_t gscale_ppb = meta->gscale_ppb != 0u
        ? meta->gscale_ppb : GYRO_SIDECAR_BASE_GSCALE_PPB;
    uint64_t scale = meta->tscale_fs;
    if (scale == 0u) {
        uint64_t hz = meta->tick_hz;
        scale = (UINT64_C(1000000000000000) + hz / 2u) / hz;
    }
    size_t pos = 0u;
    if (!append_str(out, cap, &pos, prefix) ||
        !append_ppb(out, cap, &pos, gscale_ppb) ||
        !append_str(out, cap, &pos, "\ntscale,")) {
        out[0] = '\0';
        return -1;
    }
    uint64_t t_whole = scale / UINT64_C(1000000000000000);
    uint64_t t_frac = scale % UINT64_C(1000000000000000);
    if (!append_u64(out, cap, &pos, t_whole) ||
        !append_char(out, cap, &pos, '.')) {
        out[0] = '\0';
        return -1;
    }
    for (uint64_t div = UINT64_C(100000000000000); div != 0u; div /= 10u) {
        char digit = (char)('0' + (int)((t_frac / div) % 10u));
        if (!append_char(out, cap, &pos, digit)) {
            out[0] = '\0';
            return -1;
        }
    }
    if (!append_char(out, cap, &pos, '\n')) {
        out[0] = '\0';
        return -1;
    }
    if (meta->has_meta) {
        if (!append_str(out, cap, &pos, "# fps,")) {
            out[0] = '\0';
            return -1;
        }
        if (meta->fps_num != 0u && meta->fps_den != 0u) {
            if (!append_u32(out, cap, &pos, meta->fps_num) ||
                !append_char(out, cap, &pos, '/') ||
                !append_u32(out, cap, &pos, meta->fps_den)) {
                out[0] = '\0';
                return -1;
            }
        } else if (!append_str(out, cap, &pos, "unknown")) {
            out[0] = '\0';
            return -1;
        }
        if (!append_str(out, cap, &pos, "\n# sample_rate_hz,")) {
            out[0] = '\0';
            return -1;
        }
        if (meta->sample_rate_hz != 0u) {
            if (!append_u32(out, cap, &pos, meta->sample_rate_hz)) {
                out[0] = '\0';
                return -1;
            }
        } else if (!append_str(out, cap, &pos, "unknown")) {
            out[0] = '\0';
            return -1;
        }
        uint32_t flags = meta->scale_flags;
        if (!meta->gscale_ppb) flags &= ~(uint32_t)GYRO_SCALE_CALIBRATED;
        const char *cal_note = (flags & GYRO_SCALE_CALIBRATED) != 0u
            ? ",calibrated\n" : ",uncalibrated\n";
        if (!append_str(out, cap, &pos, "\n# rate_basis,observation_rows\n# scale_flags,0x") ||
            !append_hex32(out, cap, &pos, flags) ||
            !append_str(out, cap, &pos, cal_note)) {
            out[0] = '\0';
            return -1;
        }
    }
    if (meta->dropped && (!append_str(out, cap, &pos, "# dropped_samples,") ||
                          !append_u32(out, cap, &pos, meta->dropped) ||
                          !append_char(out, cap, &pos, '\n'))) {
        out[0] = '\0';
        return -1;
    }
    if ((meta->packets && !append_packets(out, cap, &pos, meta->packets)) ||
        (meta->ibis && !append_ibis(out, cap, &pos, meta->ibis)) ||
        !append_str(out, cap, &pos, "t,gx,gy,gz\n")) {
        out[0] = '\0';
        return -1;
    }
    out[pos] = '\0';
    return (int)pos;
}

int gyro_sidecar_format_header(char *out, size_t cap, uint32_t tick_hz)
{
    gyro_sidecar_header_meta meta;
    memset(&meta, 0, sizeof(meta));
    meta.tick_hz = tick_hz;
    meta.gscale_ppb = GYRO_SIDECAR_BASE_GSCALE_PPB;
    return gyro_sidecar_format_header_ex(out, cap, &meta);
}

void gyro_sidecar_ring_reset(gyro_sidecar_ring *ring, uint32_t capacity)
{
    if (!ring)
        return;
    ring->capacity = capacity;
    ring->head = 0u;
    ring->tail = 0u;
    ring->dropped = 0u;
}

static uint32_t ring_advance(uint32_t index, uint32_t capacity)
{
    uint32_t next = index + 1u;
    return next >= capacity ? 0u : next;
}

int gyro_sidecar_ring_push(gyro_sidecar_ring *ring)
{
    if (!ring)
        return 0;
    if (ring->capacity < 2u) {
        ++ring->dropped;
        return 0;
    }
    uint32_t next = ring_advance(ring->head, ring->capacity);
    if (next == ring->tail) {
        ++ring->dropped;
        return 0;
    }
    ring->head = next;
    return 1;
}

int gyro_sidecar_ring_pop(gyro_sidecar_ring *ring)
{
    if (!ring || ring->capacity < 2u || ring->tail == ring->head)
        return 0;
    ring->tail = ring_advance(ring->tail, ring->capacity);
    return 1;
}

uint32_t gyro_sidecar_ring_count(const gyro_sidecar_ring *ring)
{
    if (!ring || ring->capacity < 2u)
        return 0u;
    if (ring->head >= ring->tail)
        return ring->head - ring->tail;
    return ring->capacity - ring->tail + ring->head;
}

int gyro_sidecar_tick_allowed(uint32_t app_ready, uint32_t enabled)
{
    return app_ready != 0u && enabled != 0u;
}

int gyro_sidecar_capture_allowed(const gyro_sidecar_gate *gate)
{
    return gate && gate->armed && gate->app_ready && gate->enabled &&
           gate->movie_state == GYRO_MOVIE_LIVE;
}

int gyro_sidecar_open_allowed(uint32_t app_ready, uint32_t enabled, int created,
                              uint32_t movie_state, const char *path)
{
    return app_ready && enabled && created && movie_state != GYRO_MOVIE_IDLE &&
           gyro_sidecar_movie_file(path);
}

gyro_sidecar_tick_events gyro_sidecar_tick_events_for(uint32_t movie_state,
                                                      uint32_t was_live)
{
    gyro_sidecar_tick_events events;
    uint32_t live = (movie_state == GYRO_MOVIE_STARTING ||
                     movie_state == GYRO_MOVIE_LIVE) ? 1u : 0u;
    events.live = live;
    events.started = (live && !was_live) ? 1u : 0u;
    events.ended = (!live && was_live) ? 1u : 0u;
    return events;
}

void gyro_sidecar_capture_init(gyro_sidecar_capture *capture)
{
    if (!capture)
        return;
    capture->capturing = 0u;
    capture->samples = 0u;
    capture->start_ticks = UINT64_MAX;
    capture->tick_hz = 0u;
}

void gyro_sidecar_capture_reset(gyro_sidecar_capture *capture)
{
    if (!capture)
        return;
    capture->capturing = 0u;
    capture->start_ticks = UINT64_MAX;
    capture->tick_hz = 0u;
}

int gyro_sidecar_capture_accept(gyro_sidecar_capture *capture,
                                uint64_t now_ticks, uint64_t tick_rate_hz)
{
    if (!capture)
        return 0;
    ++capture->samples;
    if (capture->capturing == 0u) {
        if (capture->start_ticks == UINT64_MAX)
            capture->start_ticks = now_ticks;
        capture->tick_hz = (uint32_t)tick_rate_hz;
    }
    ++capture->capturing;
    return 1;
}

int gyro_sidecar_relative_ticks(uint64_t sample_ticks, uint64_t origin,
                                uint64_t *relative)
{
    if (!relative || origin == UINT64_MAX || sample_ticks < origin)
        return 0;
    *relative = sample_ticks - origin;
    return 1;
}

gyro_sidecar_clip_results gyro_sidecar_clip_results_begin(void)
{
    gyro_sidecar_clip_results results;
    results.rows = 0u;
    results.open_rc = GYRO_SIDECAR_RESULT_NONE;
    results.write_rc = GYRO_SIDECAR_RESULT_NONE;
    results.close_rc = GYRO_SIDECAR_RESULT_NONE;
    results.commit_rc = GYRO_SIDECAR_RESULT_NONE;
    results.last_result = 0u;
    return results;
}

uint32_t gyro_sidecar_record_io_result(uint32_t *slot, uint32_t last_result,
                                       uint32_t rc)
{
    if (slot)
        *slot = rc;
    if (last_result == 0u && rc != 0u)
        return rc;
    return last_result;
}

gyro_sidecar_enable_plan gyro_sidecar_plan_enable(int on, uint32_t app_ready,
                                                  uint32_t current_enabled,
                                                  uint32_t recording)
{
    gyro_sidecar_enable_plan plan;
    plan.enabled = current_enabled;
    plan.disarm_hook = 0u;
    plan.close_recording = 0u;
    plan.reset_capture = 0u;
    plan.clear_path = 0u;
    plan.reset_clip_results = 0u;
    plan.reset_last_live = 0u;
    plan.reset_last_movie_state = 0u;
    if (on) {
        if (!app_ready)
            return plan;
        plan.enabled = 1u;
        plan.reset_capture = 1u;
        plan.clear_path = 1u;
        plan.reset_clip_results = 1u;
        plan.reset_last_live = 1u;
        plan.reset_last_movie_state = 1u;
        return plan;
    }
    plan.enabled = 0u;
    plan.disarm_hook = 1u;
    plan.close_recording = (app_ready && recording) ? 1u : 0u;
    plan.reset_capture = 1u;
    plan.clear_path = 1u;
    plan.reset_last_live = 1u;
    return plan;
}

gyro_sidecar_stop_plan gyro_sidecar_plan_stop_ex(
    const char *sidecar_path, uint32_t samples, uint64_t start_ticks,
    uint32_t tick_hz, const gyro_sidecar_header_meta *meta)
{
    gyro_sidecar_stop_plan plan;
    memset(&plan, 0, sizeof(plan));
    plan.status = GYRO_SIDECAR_STOP_NO_PATH;
    if (!sidecar_path || !sidecar_path[0])
        return plan;
    size_t path_length = 0u;
    while (path_length < GYRO_SIDECAR_PATH_MAX && sidecar_path[path_length])
        ++path_length;
    if (path_length == 0u || path_length >= GYRO_SIDECAR_PATH_MAX)
        return plan;
    memcpy(plan.path, sidecar_path, path_length + 1u);
    if (!gyro_sidecar_make_temp_path(plan.path, plan.temp, sizeof(plan.temp))) {
        plan.status = GYRO_SIDECAR_STOP_BAD_TEMP;
        return plan;
    }
    if (start_ticks == UINT64_MAX) {
        plan.status = GYRO_SIDECAR_STOP_NO_ORIGIN;
        return plan;
    }
    if (samples == 0u) {
        plan.status = GYRO_SIDECAR_STOP_NO_SAMPLES;
        return plan;
    }
    if (tick_hz == 0u) {
        plan.status = GYRO_SIDECAR_STOP_NO_RATE;
        return plan;
    }
    gyro_sidecar_header_meta effective;
    if (meta) {
        effective = *meta;
        if (effective.tick_hz == 0u)
            effective.tick_hz = tick_hz;
    } else {
        memset(&effective, 0, sizeof(effective));
        effective.tick_hz = tick_hz;
        effective.gscale_ppb = GYRO_SIDECAR_BASE_GSCALE_PPB;
    }
    int header_length = gyro_sidecar_format_header_ex(plan.header,
                                                      sizeof(plan.header),
                                                      &effective);
    if (header_length < 0) {
        plan.status = GYRO_SIDECAR_STOP_HEADER_OVERFLOW;
        return plan;
    }
    plan.header_length = (uint32_t)header_length;
    plan.status = GYRO_SIDECAR_STOP_READY;
    return plan;
}

gyro_sidecar_stop_plan gyro_sidecar_plan_stop(const char *sidecar_path,
                                              uint32_t samples,
                                              uint64_t start_ticks,
                                              uint32_t tick_hz)
{
    return gyro_sidecar_plan_stop_ex(sidecar_path, samples, start_ticks,
                                     tick_hz, 0);
}

int gyro_sidecar_close_succeeded(int flush_ok, uint32_t close_rc)
{
    return flush_ok && close_rc == 0u;
}

int gyro_sidecar_commit_clip(int rename_ok, uint32_t *clips_done)
{
    if (!rename_ok)
        return -1;
    if (clips_done)
        ++(*clips_done);
    return 0;
}

int gyro_sidecar_decode_branch(uint32_t word, uint64_t site, uint64_t *target)
{
    if (!target)
        return 0;
    if ((word & UINT32_C(0xfc000000)) != UINT32_C(0x14000000))
        return 0;
    int32_t offset = (int32_t)(word & UINT32_C(0x03ffffff));
    if ((offset & INT32_C(0x02000000)) != 0)
        offset -= INT32_C(0x04000000);
    int64_t base = (int64_t)site;
    int64_t resolved = base + (int64_t)offset * INT64_C(4);
    *target = (uint64_t)resolved;
    return 1;
}

int gyro_sidecar_route_target_ok(uint32_t word, uint64_t site,
                                 uint64_t stock_target,
                                 uint64_t veneer_begin, uint64_t veneer_end)
{
    uint64_t target = 0u;
    if (!gyro_sidecar_decode_branch(word, site, &target))
        return 0;
    if (target == stock_target)
        return 0;
    return target >= veneer_begin && target < veneer_end;
}

gyro_sidecar_route_plan gyro_sidecar_plan_route(int on, int app_ready,
                                                int enabled, int branch_valid,
                                                uint32_t current_route_installed)
{
    gyro_sidecar_route_plan plan;
    plan.result = 0;
    plan.hook_armed = 0u;
    plan.route_installed = current_route_installed;
    if (!on) {
        plan.route_installed = 0u;
        return plan;
    }
    if (!app_ready || !enabled) {
        plan.result = -1;
        return plan;
    }
    if (!branch_valid) {
        plan.route_installed = 0u;
        plan.result = -1;
        return plan;
    }
    plan.route_installed = 1u;
    plan.hook_armed = 1u;
    return plan;
}

gyro_sidecar_open_plan gyro_sidecar_plan_open_reply(int32_t reply_result,
                                                    int capability_denied,
                                                    uint64_t binding_value,
                                                    uint32_t now_ms)
{
    gyro_sidecar_open_plan plan;
    plan.outcome = GYRO_SIDECAR_OPEN_ERROR;
    plan.binding = 0u;
    plan.retry_at_ms = 0u;
    plan.error = 0;
    if (capability_denied && binding_value == 0u) {
        plan.outcome = GYRO_SIDECAR_OPEN_RETRY;
        plan.retry_at_ms = now_ms + GYRO_SIDECAR_OPEN_RETRY_MS;
        plan.error = reply_result;
        return plan;
    }
    if (reply_result != 0 || binding_value == 0u) {
        plan.outcome = GYRO_SIDECAR_OPEN_ERROR;
        plan.error = reply_result != 0
            ? reply_result : GYRO_SIDECAR_OPEN_ERR_NO_BINDING;
        return plan;
    }
    plan.outcome = GYRO_SIDECAR_OPEN_ACCEPT;
    plan.binding = binding_value;
    plan.error = 0;
    return plan;
}

int gyro_sidecar_retry_due(uint32_t now_ms, uint32_t retry_at_ms)
{
    return now_ms >= retry_at_ms;
}

static uint32_t read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

gyro_sidecar_status_reply gyro_sidecar_status_from_reply(int reply_ok,
                                                         const uint8_t *data,
                                                         size_t bytes)
{
    gyro_sidecar_status_reply reply;
    memset(&reply, 0, sizeof(reply));
    reply.auto_delay = GYRO_SIDECAR_STATUS_DELAY;
    if (!reply_ok || !data || bytes < GYRO_SIDECAR_STATUS_BYTES)
        return reply;
    reply.available = 1;
    reply.status.clips_done = read_le32(data + 0u);
    reply.status.rows = read_le32(data + 4u);
    reply.status.recording = read_le32(data + 8u);
    reply.status.last_error = read_le32(data + 12u);
    return reply;
}

int gyro_sidecar_format_status_text(char *out, size_t cap,
                                    const gyro_sidecar_status_reply *reply)
{
    if (!out || cap == 0u || !reply)
        return -1;
    out[0] = '\0';
    size_t pos = 0u;
    int ok;
    if (!reply->available) {
        ok = append_str(out, cap, &pos, GYRO_TEXT_UNAVAILABLE);
    } else if (reply->status.last_error != 0u) {
        ok = append_str(out, cap, &pos, GYRO_TEXT_WRITE_ERROR_PREFIX) &&
             append_u32(out, cap, &pos, reply->status.last_error);
    } else {
        const char *prefix = reply->status.recording != 0u
            ? GYRO_TEXT_RECORDING_PREFIX : GYRO_TEXT_EXPORTED_PREFIX;
        ok = append_str(out, cap, &pos, prefix) &&
             append_u32(out, cap, &pos, reply->status.clips_done) &&
             append_str(out, cap, &pos, GYRO_TEXT_CLIP_SEPARATOR) &&
             append_u32(out, cap, &pos, reply->status.rows);
    }
    if (!ok) {
        out[0] = '\0';
        return -1;
    }
    out[pos] = '\0';
    return (int)pos;
}

gyro_sidecar_ui_plan gyro_sidecar_plan_ui_event(int is_action_control,
                                                int is_activate)
{
    gyro_sidecar_ui_plan plan;
    if (is_action_control && is_activate) {
        plan.submit_status = 1;
        plan.refresh_ui = 0;
        plan.reset_auto_delay = 1;
    } else {
        plan.submit_status = 0;
        plan.refresh_ui = 1;
        plan.reset_auto_delay = 0;
    }
    return plan;
}

gyro_sidecar_poll_decision gyro_sidecar_poll_step(uint32_t *auto_delay)
{
    if (!auto_delay)
        return GYRO_SIDECAR_POLL_WAIT;
    if (*auto_delay != 0u) {
        --(*auto_delay);
        return GYRO_SIDECAR_POLL_WAIT;
    }
    return GYRO_SIDECAR_POLL_SUBMIT_STATUS;
}
