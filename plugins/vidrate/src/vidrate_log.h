/* H.265 diagnostics for the vidrate worker only.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 */
static char text[4096], *end = text, *log_first = text;
static uint32_t line_phase = UINT32_MAX, line_take, line_result;
static uint32_t copy_cursor, copy_head, history_available;
static uint32_t observed_bps, observed_limit;

static void reset_log(void)
{
    line_phase = UINT32_MAX;
    line_take = line_result = copy_cursor = copy_head = history_available = 0u;
    observed_bps = observed_limit = 0u;
    log_first = end = text;
    *end = 0;
}

static void begin_log(void)
{
    log_first = end = fxh_put(text, "VIDRATE 0.1.7\r\n"
        "# ms=system counter timestamp at log time (ms, low 32 bits), ready/reason=ProRes 422 non-HQ support\r\n"
        "# used=target bit/s, row_applied=scaled, skipped=missed copies, file bitrate unknown\r\n");
}

/* Reserve a full line before appending. Even the longer status line has
 * at most 18 ten-digit numbers, its labels, an optional HQ note and CRLF.
 * Keep the header and move only complete records when the buffer fills. */
static void start_line(uint32_t take, uint32_t phase)
{
    if ((uint32_t)(end - text) > sizeof text - 384u) {
        char *src = log_first;
        do {
            while (src < end && *src++ != '\n') {}
        } while ((uint32_t)(end - src) + (uint32_t)(log_first - text) > sizeof text - 384u);
        char *dst = log_first;
        while (src < end) *dst++ = *src++;
        end = dst;
    }
    end = fxh_num(fxh_put(end, "ms "), fxh_ms());
    end = fxh_num(fxh_put(end, " take "), take);
    end = fxh_num(fxh_put(end, " phase "), phase);
}

static void number(const char *name, uint32_t v) { end = fxh_num(fxh_put(end, name), v); }
static void log_row(const RwhqCopy *r)
{
    start_line(r->session, r->phase);
    number(" h265 ", r->percent); number(" row ", r->row); number(" result ", r->result);
    number(" size ", r->width); number("x", r->height); number(" fps ", r->fps_num); number("/", r->fps_den);
    number(" stock ", r->stock_bps); number(" used ", r->target_bps);
    number(" row_applied ", r->result == RWHQ_ROW_SCALED);
}

static void observe_target(const RwhqCopy *r)
{
    observed_bps = 0u;
    if (r->percent != percent[used[H265]] || set[H265] != used[H265] ||
        (prores.recording && prores.recordings != r->session)) return;
    const uint32_t wanted = (uint32_t)((uint64_t)r->stock_bps * r->percent / 100u);
    if (r->result == RWHQ_ROW_SCALED || r->result == RWHQ_ROW_FULL_RATE) {
        observed_limit = r->target_bps > wanted;
        observed_bps = r->target_bps;
    }
}

static int valid_copy(const RwhqCopy *r)
{
    if (!r->session || (r->phase != 1u && r->phase != 2u) || r->row < 13u || r->row > 60u ||
        !r->width || !r->height || (r->bits != 8u && r->bits != 10u) ||
        !r->fps_num || !r->fps_den || !r->stock_bps || !r->target_bps ||
        r->percent < RWHQ_PERCENT_MIN || r->percent > 100u) return 0;
    if (r->result == RWHQ_ROW_SCALED)
        return r->target_bps < r->stock_bps &&
               r->target_bps >= (uint64_t)r->stock_bps * r->percent / 100u;
    return r->target_bps == r->stock_bps &&
           ((r->result == RWHQ_ROW_FULL_RATE && r->percent == 100u) ||
            r->result == RWHQ_ROW_KEEPS_CLASS || r->result == RWHQ_ROW_NOT_SELECTED ||
            r->result == RWHQ_ROW_TOO_LOW);
}

/* Validate the entire reply before writing any line or moving the cursor.
 * A BUSY or bad reply never changes an acknowledged setting. */
static int collect_copies(void)
{
    const FxServiceReply *reply = 0;
    static RwhqCopies batch;
    if (!history_available || copy_head <= copy_cursor || fxh_stopping()) return 0;
    if (fxh_call(port[H265], RWHQ_OP_COPIES, &copy_cursor, sizeof copy_cursor, &reply) != FX_OK ||
        !reply || reply->bytes != sizeof batch) return 0;
    for (uint32_t i = 0; i < sizeof batch; ++i) ((uint8_t *)&batch)[i] = reply->data[i];
    if (batch.version != RWHQ_COPIES_VERSION || !batch.count || batch.count > RWHQ_COPIES_MAX ||
        batch.next < copy_head || batch.next - copy_cursor < batch.count ||
        batch.next - copy_cursor - batch.count != batch.skipped) return 0;
    for (uint32_t i = 0; i < batch.count; ++i) if (!valid_copy(&batch.rows[i])) return 0;
    for (uint32_t i = 0; i < batch.count; ++i) {
        const RwhqCopy *r = &batch.rows[i];
        log_row(r);
        number(" bits ", r->bits); number(" source copy seq ", batch.next - batch.count + i + 1u);
        number(" skipped ", i ? 0u : batch.skipped);
        if (reply->value[2]) number(" busy_total ", (uint32_t)reply->value[2]);
        end = fxh_put(end, "\r\n");
        observe_target(r);
    }
    copy_cursor = batch.next;
    return 1;
}

/* Current STATUS is cleared on drain. With copy history, omit duplicate
 * phase samples but retain a status line for an active ProRes selection. */
static void note(void)
{
    if (prores.recording == line_phase && prores.recordings == line_take && h265.row_result == line_result) return;
    const int initial = line_phase == UINT32_MAX;
    line_phase = prores.recording;
    line_take = prores.recordings;
    line_result = h265.row_result;
    const RwhqCopy row = {line_take, line_phase, h265.percent, h265.row, line_result,
                          h265.width, h265.height, h265.bits, h265.fps_num, h265.fps_den,
                          h265.stock_bps, h265.target_bps};
    if (h265.available && (line_phase == 1u || line_phase == 2u)) {
        observed_bps = 0u;
        if (h265.applied || h265.row_result == RWHQ_ROW_FULL_RATE) observe_target(&row);
    }
    if (history_available && !initial && !(prores.grade && line_phase == 2u && !line_result)) return;
    log_row(&row);
    number(" blocked ", h265.blocked_by); number(" unverified ", h265.unverified);
    end = fxh_put(end, " source poll");
    number(" prores ", prores.grade); number(" ready ", prores.ready); number(" reason ", prores.reason);
    if (!prores.ready && prores.reason == FX_CAPABILITY) end = fxh_put(end, " (FX_CAPABILITY, HQ only)");
    end = fxh_put(end, "\r\n");
}
