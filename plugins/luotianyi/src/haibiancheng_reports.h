/* NFD8 per-take diagnostics. Included by the single service owner. */
typedef struct {
    NfStatus status;
    uint32_t file_number, missed_sessions, checkpoint_reason;
    uint32_t uptime_ms, saves, failures, polls, sets, opens, open_rc, query_rc, set_rc;
} Report;
enum { FIRST = 1, PERIODIC, STOPPED, IDLE_TAIL, UNLOAD, DISABLED };
_Static_assert(sizeof(Report)==476u,"NFD8 log");

/* A hint speeds up discovery after a restart. Never trust the hint alone:
 * even a stale index must not let a new recording truncate an existing log. */
static uint32_t sequence, next_file, file_number, missed, saved, saved_reason;
static uint32_t last_save, retry_at, pending;
static char path[13];

static int reserve_name(void)
{
    if (file_number) return 1;
    if (!next_file) {
        uint32_t hint[2];
        next_file = 1;
        if (fxh_load("LT8INDEX.BIN", hint, sizeof hint)==8 && hint[1]==~hint[0] &&
            hint[0] && hint[0]<=999999u) next_file = hint[0];
    }
    /* Bound card service calls on recovery from a lost index. */
    for (unsigned tries=0; tries<8; ++tries) {
        if (next_file>999999u) return 0;
        path[0]='L'; path[1]='8';
        uint32_t t=next_file;
        for (unsigned k=8; k>2; --k) { path[k-1]=(char)('0'+t%10u); t/=10u; }
        path[8]='.'; path[9]='B'; path[10]='I'; path[11]='N'; path[12]=0;
        int exists=fxh_exists(path);
        if (exists<0) return 0;
        if (exists) { ++next_file; continue; }
        file_number=next_file++;
        const uint32_t hint[2]={next_file,~next_file};
        (void)fxh_save("LT8INDEX.BIN",hint,sizeof hint);
        return 1;
    }
    return 0;
}

static int checkpoint(const NfStatus *current, uint32_t reason)
{
    if (!current->blocks) return 1;
    if (!reserve_name()) { ++failures; return 0; }
    Report rec = {*current, file_number, missed, reason, fxh_ms(), saves+1u, failures,
                  polls, sets, opens, open_rc, query_rc, set_rc};
    if (fxh_save(path, &rec, sizeof rec) != 0) { ++failures; return 0; }
    ++saves;
    saved=current->blocks;
    saved_reason=reason;
    last_save=fxh_ms();
    pending=0;
    return 1;
}

static void select_take(uint32_t id)
{
    sequence=id;
    file_number=saved=saved_reason=saves=failures=last_save=pending=retry_at=0;
}

static void flush_reports(int leaving)
{
    const uint32_t now=fxh_ms();
    if (pending && !leaving && now-retry_at<400u) return;
    /* Fetch even a recording which started and ended between two polls.
       The last seven closed takes are available alongside the current one. */
    if (state.sequence-sequence>=NF_HISTORY) {
        const uint32_t oldest=state.sequence-(NF_HISTORY-1u);
        missed+=oldest-sequence-(sequence==0u ? 1u : 0u);
        select_take(oldest);
    }
    while (sequence!=state.sequence) {
        NfStatus previous;
        if (sequence || saved || pending) {
            if (!snapshot(&sequence,&previous)) return;
            if (previous.blocks && (saved!=previous.blocks || saved_reason!=STOPPED)) {
                if (!checkpoint(&previous,STOPPED)) {
                    pending=STOPPED; retry_at=fxh_ms(); return;
                }
            }
        }
        select_take(sequence+1u);
    }
    if (!state.blocks) return;
    const int dirty=state.blocks!=saved;
    const int stopped=state.take_session && state.session!=state.take_session;
    uint32_t reason=0;
    if (stopped && (dirty || saved_reason!=STOPPED)) reason=STOPPED;
    else if (leaving && dirty) reason=UNLOAD;
    else if (pending) reason=pending;
    else if (dirty) {
        if (!state.active) reason=DISABLED;
        else if (!saved) reason=FIRST;
        else if (state.idle_ms>=800u) reason=IDLE_TAIL;
        else if (now-last_save>=2400u) reason=PERIODIC;
    }
    if (reason && !checkpoint(&state,reason)) { pending=reason; retry_at=fxh_ms(); }
}

