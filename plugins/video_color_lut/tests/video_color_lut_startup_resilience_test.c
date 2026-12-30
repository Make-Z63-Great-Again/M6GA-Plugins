/*
 * Host resilience test for video_color_lut startup:
 * 1) Each of the 6 runtime services fails transiently -> menu rows still
 *    declare immediately, diag reports exact step/svc/err/retry, recovers
 *    and publishes FxZ63VideoColorView.
 * 2) Each of the 6 runtime services responds slowly (250/500ms) -> recovers
 *    and publishes.
 * 3) Late APP_READY (ar_src=3) -> menu rows declare immediately, selecting
 *    S-Log3 or Log3G10 auto-enables and persists gate code 14, and the view
 *    eventually publishes with supported_logs == 0x7u.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_menu3.h"

extern int fenestra_module_entry(const FxModuleServices *base);

#define MAX_BINDINGS 16

typedef struct {
    uint64_t handle;
    char name[48];
    uint32_t version;
} MockBinding;

typedef struct {
    int fail_target;        /* 0..5: color, tone, photo, display, config, file; -1 none */
    int fail_remaining;     /* fail N times with FX_INTERRUPTED */
    uint64_t delay_ms;      /* simulated reply delay */
    int late_app_ready;     /* refuse runtime services until time_ms >= 3000 */
    uint64_t now_ms;
    uint32_t next_seq;
    int pending;
    uint64_t ready_at;
    FxServiceReply reply;
    FxServiceExchange exchange;
    MockBinding bindings[MAX_BINDINGS];
    int nbindings;
    uint32_t gate_on;
    uint32_t gate_set_calls;
    uint32_t gate_persist_calls;
    int reg_log;
    int reg_va;
    uint32_t log_place;
    uint32_t va_place;
    uint32_t log_handle;
    uint32_t va_handle;
    uint32_t file_handle;
    uint32_t menu2_unreg_calls;
    uint32_t menu3_unreg_calls;
    uint32_t lifecycle_finish_calls;
    uint32_t last_menu_update_val;
    int menu_update_count;
    int fail_color_commit;
    int recording;
    uint32_t commit_refused;
    int fail_gate_persist;
    uint32_t sim_file_type;
    int sim_sdr;            /* the camera records without Log */
    uint32_t pending_event_handle;
    uint32_t pending_event_kind;
    uint32_t pending_event_val;
    int has_pending_event;
    int has_pending_ui_cmd;
    uint32_t pending_ui_op;
    uint32_t pending_ui_arg0;
    int view_published;
    FxZ63VideoColorView last_view;
    int diag_published;
    FxZ63VideoColorDiag last_diag;
    int saw_diag_err;
    char saw_diag_svc[16];
    uint32_t saw_diag_retry;
    /* Bulk LUT load simulation */
    int lut_sim_enabled;
    uint32_t lut_sim_route;
    int lut_sim_nlog;       /* LUT.CFG names a file for N-Log too */
    int lut_refuse_bulk;
    const uint8_t *lut_sim_data;
    uint32_t lut_sim_len;
    uint32_t lut_sim_pos;
    uint32_t lut_bulk_reads;
    uint32_t lut_chunk_reads;
    uint32_t lut_cfg_reads;
    uint32_t va_staged_count;
    int curve_committed_before_lut_done;
    int color_committed_once;
    uint32_t generation, committed;
    uint32_t sim_va_mode;
    /* Vertical LUT list & display clear tracking */
    int lut_list_sim_enabled;
    uint32_t dir_next_idx;
    uint32_t lut_list_packets;
    uint32_t lut_list_total;
    uint32_t lut_list_log;
    char lut_list_names[32][64];
    uint32_t list_meta_mask;
    uint32_t display_clear_count;
} SimState;

static SimState g_sim;

static const char *k_six[6] = {
    FX_Z63_VIDEO_COLOR_BINDING,
    FX_Z63_VIDEO_TONE_BINDING,
    FX_Z63_VIDEO_PHOTO_LOG_BINDING,
    FX_Z63_VIDEO_LOG_DISPLAY_BINDING,
    FX_Z63_CARD_CONFIG_BINDING,
    FX_Z63_FILE_BINDING,
};

static const char *k_short[6] = {
    "color", "tone", "photo", "display", "config", "file",
};

static MockBinding *find_binding(uint64_t handle) {
    for (int i = 0; i < g_sim.nbindings; ++i)
        if (g_sim.bindings[i].handle == handle)
            return &g_sim.bindings[i];
    return NULL;
}

static void pump_exchange(void) {
    FxServiceExchange *ex = &g_sim.exchange;
    if (g_sim.pending && g_sim.now_ms >= g_sim.ready_at) {
        ex->reply = g_sim.reply;
        g_sim.pending = 0;
        return;
    }
    if (ex->request.sequence == g_sim.next_seq || ex->request.sequence == 0u)
        return;
    const FxServiceRequest *req = &ex->request;
    g_sim.next_seq = req->sequence;

    FxServiceReply out;
    memset(&out, 0, sizeof(out));
    out.sequence = req->sequence;
    out.result = (uint32_t)FX_OK;
    uint64_t delay = 0u;

    if (req->operation == FX_S_PLATFORM && req->arg[0] == FX_BIND_OPEN) {
        char name[48] = {0};
        uint32_t n = req->bytes < 47u ? req->bytes : 47u;
        memcpy(name, req->data, n);
        int idx = -1;
        for (int i = 0; i < 6; ++i)
            if (strcmp(name, k_six[i]) == 0)
                idx = i;
        if (idx >= 0) {
            delay = g_sim.delay_ms;
            if (g_sim.late_app_ready && g_sim.now_ms < 3000u) {
                out.result = (uint32_t)FX_INTERRUPTED;
            } else if (idx == g_sim.fail_target && g_sim.fail_remaining > 0) {
                --g_sim.fail_remaining;
                out.result = (uint32_t)FX_INTERRUPTED;
            }
        }
        if (out.result == (uint32_t)FX_OK) {
            if (g_sim.nbindings >= MAX_BINDINGS) {
                fprintf(stderr, "TOO MANY OPENS! last=%s fail_target=%d now=%llu\n",
                        name, g_sim.fail_target, (unsigned long long)g_sim.now_ms);
                abort();
            }
            MockBinding *b = &g_sim.bindings[g_sim.nbindings++];
            b->handle = (uint64_t)(100 + g_sim.nbindings);
            strcpy(b->name, name);
            b->version = (uint32_t)req->arg[2];
            out.value[0] = b->handle;
            out.value[1] = (uint64_t)FX_BIND_DEVICE;
            out.value[2] = (uint64_t)FX_CALL_DEVICE;
        }
    } else if (req->operation == FX_S_LIFECYCLE &&
               req->arg[0] == FX_LIFE_FINISH) {
        ++g_sim.lifecycle_finish_calls;
    } else if (req->operation == FX_S_PLATFORM && req->arg[0] == FX_BIND_CALL) {
        MockBinding *b = find_binding(req->arg[1]);
        assert(b != NULL);
        uint32_t subop = (uint32_t)req->arg[2];
        if (strcmp(b->name, FX_Z63_MENU_BINDING) == 0) {
            uint32_t op = subop & 0xffu;
            if ((subop >> 8) == FX_Z63_MENU3_VERSION &&
                op == FX_Z63_MENU3_UNREGISTER) {
                ++g_sim.menu3_unreg_calls;
            } else if (op == FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                memcpy(&row, req->data, sizeof(row));
                if (strcmp(row.id, "videocol.log") == 0) {
                    g_sim.reg_log = 1;
                    g_sim.log_place = row.place;
                    g_sim.log_handle = 1u;
                    out.value[0] = 1u;
                } else if (strcmp(row.id, "videocol.va") == 0) {
                    g_sim.reg_va = 1;
                    g_sim.va_place = row.place;
                    g_sim.va_handle = 2u;
                    out.value[0] = 2u;
                } else if (strcmp(row.id, "videocol.file") == 0) {
                    assert(row.control == FX_Z63_MENU2_CONTROL_LIST);
                    g_sim.file_handle = 3u;
                    out.value[0] = 3u;
                } else if (strcmp(row.id, "videocol.str") == 0) {
                    out.value[0] = 4u;
                } else if (strcmp(row.id, "videocol.kind") == 0) {
                    out.value[0] = 5u;
                } else if (strcmp(row.id, "videocol.route") == 0) {
                    out.value[0] = 6u;
                } else if (strcmp(row.id, "videocol.photo") == 0) {
                    out.value[0] = 7u;
                } else if (strcmp(row.id, "videocol.gate") == 0) {
                    assert(row.place == FX_Z63_MENU_PLACE_CAT_VIDEO);
                    assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
                    g_sim.log_handle = 9u;
                    out.value[0] = 9u;
                } else {
                    out.value[0] = 8u;
                }
            } else if (op == FX_Z63_MENU2_LIST_SET) {
                FxZ63Menu2ListChunk chunk;
                memcpy(&chunk, req->data, sizeof(chunk));
                assert(chunk.count <= FX_Z63_MENU2_LIST_CHUNK);
                assert(chunk.total <= FX_Z63_MENU2_LIST_MAX);
                if (chunk.offset == 0u) {
                    memset(g_sim.lut_list_names, 0, sizeof(g_sim.lut_list_names));
                    g_sim.lut_list_total = chunk.total;
                    g_sim.lut_list_log = g_sim.last_view.log_type;
                }
                for (uint32_t i = 0u; i < chunk.count && chunk.offset + i < 32u; ++i) {
                    uint32_t k = 0u;
                    while (k < 63u && k < FX_Z63_MENU2_LIST_LABEL_UTF16 && chunk.labels[i][k]) {
                        g_sim.lut_list_names[chunk.offset + i][k] =
                            chunk.labels[i][k] < 128u ? (char)chunk.labels[i][k] : '?';
                        ++k;
                    }
                    g_sim.lut_list_names[chunk.offset + i][k] = '\0';
                }
                ++g_sim.lut_list_packets;
            } else if (op == FX_Z63_MENU2_UNREGISTER) {
                ++g_sim.menu2_unreg_calls;
            } else if (op == FX_Z63_MENU2_UPDATE) {
                FxZ63Menu2Update up;
                memcpy(&up, req->data, sizeof(up));
                if (up.handle == g_sim.log_handle) {
                    g_sim.last_menu_update_val = up.value;
                    ++g_sim.menu_update_count;
                }
            } else if (op == FX_Z63_MENU2_EVENT) {
                uint32_t h = 0u;
                memcpy(&h, req->data, sizeof(h));
                if (g_sim.has_pending_event && h == g_sim.pending_event_handle) {
                    uint32_t kind = g_sim.pending_event_kind
                        ? g_sim.pending_event_kind : FX_Z63_MENU2_CONTROL_CHOICE;
                    FxZ63Menu2Event ev = {h, kind, g_sim.pending_event_val, 0u};
                    memcpy(out.data, &ev, sizeof(ev));
                    out.bytes = (uint32_t)sizeof(ev);
                    g_sim.has_pending_event = 0;
                    g_sim.pending_event_kind = 0u;
                } else {
                    out.result = (uint32_t)FX_EMPTY;
                }
            }
        } else if (strcmp(b->name, FX_Z63_GATE_BINDING) == 0) {
            if (subop == FX_Z63_GATE_LOOKUP) {
                out.value[0] = 14u;
            } else if (subop == FX_Z63_GATE_GET) {
                out.value[0] = g_sim.gate_on;
            } else if (subop == FX_Z63_GATE_SET) {
                FxZ63GateRequest gs;
                memcpy(&gs, req->data, sizeof(gs));
                g_sim.gate_on = gs.value ? 1u : 0u;
                ++g_sim.gate_set_calls;
            } else if (subop == FX_Z63_GATE_PERSIST) {
                ++g_sim.gate_persist_calls;
                if (g_sim.fail_gate_persist)
                    out.result = (uint32_t)FX_BUSY;
            }
        } else if (strcmp(b->name, FX_Z63_VIDEO_COLOR_BINDING) == 0) {
            delay = g_sim.delay_ms;
            if (subop == FX_Z63_VIDEO_COLOR_STATUS) {
                FxZ63VideoColorStatus st = {g_sim.generation, FX_Z63_VIDEO_COLOR_STATUS_ATTACHED |
                    (g_sim.committed ? FX_Z63_VIDEO_COLOR_STATUS_COMMITTED : 0u)};
                memcpy(out.data, &st, sizeof(st));
                out.bytes = (uint32_t)sizeof(st);
            } else if (subop == FX_Z63_VIDEO_COLOR_UI_VIEW) {
                memcpy(&g_sim.last_view, req->data, sizeof(g_sim.last_view));
                g_sim.view_published = 1;
            } else if (subop == FX_Z63_VIDEO_COLOR_UI_DIAG) {
                memcpy(&g_sim.last_diag, req->data, sizeof(g_sim.last_diag));
                g_sim.diag_published = 1;
                if (g_sim.last_diag.err != 0u) {
                    if (!g_sim.saw_diag_err) {
                        g_sim.saw_diag_err = 1;
                        memcpy(g_sim.saw_diag_svc, g_sim.last_diag.svc, 15);
                        g_sim.saw_diag_svc[15] = '\0';
                    }
                    if (g_sim.last_diag.retry > g_sim.saw_diag_retry)
                        g_sim.saw_diag_retry = g_sim.last_diag.retry;
                }
            } else if (subop == FX_Z63_VIDEO_COLOR_STAGE_CURVE ||
                       subop == FX_Z63_VIDEO_COLOR_COMMIT) {
                if (g_sim.fail_color_commit)
                    out.result = (uint32_t)FX_STATE;
                else if (subop == FX_Z63_VIDEO_COLOR_COMMIT && g_sim.recording) {
                    ++g_sim.commit_refused;
                    out.result = (uint32_t)FX_BUSY;
                } else if (subop == FX_Z63_VIDEO_COLOR_COMMIT) {
                    FxZ63VideoColorCommit commit;
                    memcpy(&commit, req->data, sizeof(commit));
                    g_sim.color_committed_once = g_sim.committed = 1;
                    out.value[0] = ++g_sim.generation;
                    out.value[1] = commit.log_type;
                    if (g_sim.lut_sim_enabled &&
                        g_sim.lut_sim_pos < g_sim.lut_sim_len)
                        g_sim.curve_committed_before_lut_done = 1;
                }
            } else if (subop == FX_Z63_VIDEO_COLOR_RESTORE) {
                g_sim.committed = 0u;
                out.value[0] = ++g_sim.generation;
            } else if (subop == FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST) {
                ++g_sim.va_staged_count;
            } else if (subop == FX_Z63_VIDEO_COLOR_UI_POLL) {
                if (g_sim.has_pending_ui_cmd) {
                    FxZ63VideoColorCommand cmd = {g_sim.pending_ui_op, g_sim.pending_ui_arg0, 0, 0};
                    memcpy(out.data, &cmd, sizeof(cmd));
                    out.bytes = (uint32_t)sizeof(cmd);
                    g_sim.has_pending_ui_cmd = 0;
                } else {
                    out.result = (uint32_t)FX_EMPTY;
                }
            }
        } else if (strcmp(b->name, FX_Z63_VIDEO_TONE_BINDING) == 0) {
            delay = g_sim.delay_ms;
            FxZ63VideoToneRequest req_t;
            uint32_t val = g_sim.sim_file_type ? g_sim.sim_file_type : 3u;
            if (req->bytes == (uint32_t)sizeof(req_t)) {
                memcpy(&req_t, req->data, sizeof(req_t));
                if (req_t.key == FX_Z63_TONE_KEY_TONE_H265 ||
                    req_t.key == FX_Z63_TONE_KEY_TONE_PRORES)
                    val = g_sim.sim_sdr ? 0u : 2u;
                else if (req_t.key == FX_Z63_TONE_KEY_VIEW_ASSIST) {
                    if (subop == FX_Z63_VIDEO_TONE_SET)
                        g_sim.sim_va_mode = req_t.value;
                    val = g_sim.sim_va_mode;
                }
            }
            FxZ63VideoToneState ts = {val, 1u};
            memcpy(out.data, &ts, sizeof(ts));
            out.bytes = (uint32_t)sizeof(ts);
        } else if (strcmp(b->name, FX_Z63_FILE_BINDING) == 0) {
            delay = g_sim.delay_ms;
            if (!g_sim.lut_sim_enabled) {
                out.result = (uint32_t)FX_STATE;
            } else if (subop == FX_FILE_OPEN) {
                FxFileRequest fr;
                memcpy(&fr, req->data, sizeof(fr));
                if (strcmp(fr.name, "LUT.CFG") == 0) {
                    out.value[0] = 500u;
                } else if (strcmp(fr.name, "LUTS\\LOG3G10\\red.cube") == 0 ||
                           strncmp(fr.name, "LUTS\\NLOG\\", 10) == 0 ||
                           strncmp(fr.name, "LUTS\\SLOG3\\slog_", 16) == 0) {
                    g_sim.lut_sim_pos = 0u;
                    out.value[0] = 501u;
                } else {
                    out.result = (uint32_t)FX_IO;
                }
            } else if (subop == FX_FILE_READ_MODULE) {
                if (g_sim.lut_refuse_bulk) {
                    out.result = (uint32_t)FX_CAPABILITY;
                } else {
                    FxFileModuleRequest mr;
                    memcpy(&mr, req->data, sizeof(mr));
                    assert(mr.reserved == 0u && mr.bytes > 0u && mr.address != 0u);
                    uint32_t rem = g_sim.lut_sim_len - g_sim.lut_sim_pos;
                    uint32_t n = rem < mr.bytes ? rem : mr.bytes;
                    if (n > 0u) {
                        memcpy((void *)(uintptr_t)mr.address,
                               g_sim.lut_sim_data + g_sim.lut_sim_pos, n);
                        g_sim.lut_sim_pos += n;
                    }
                    ++g_sim.lut_bulk_reads;
                    out.value[0] = n;
                }
            } else if (subop == FX_FILE_READ) {
                FxFileRequest fr;
                memcpy(&fr, req->data, sizeof(fr));
                if (fr.handle == 500u) {
                    /* Synthesize valid FXLUT3 LUT.CFG pointing to red.cube */
                    extern int vcl_lut_cfg_build(uint8_t out[248], const void *cfg);
                    uint8_t cfg_buf[204] = {0};
                    uint32_t strength = 100u;
                    uint32_t route = g_sim.lut_sim_route;
                    uint32_t flags = 4u;
                    memcpy(cfg_buf + 0, &strength, 4);
                    memcpy(cfg_buf + 4, &route, 4);
                    memcpy(cfg_buf + 8, &flags, 4);
                    strcpy((char *)(cfg_buf + 12 + 2 * 64), "red.cube");
                    if (g_sim.lut_sim_nlog)
                        strcpy((char *)(cfg_buf + 12), "nlog.cube");
                    uint8_t raw[248];
                    assert(vcl_lut_cfg_build(raw, cfg_buf) == 0);
                    memcpy(out.data, raw, 248);
                    out.bytes = 248u;
                    ++g_sim.lut_cfg_reads;
                } else if (fr.handle == 501u) {
                    uint32_t rem = g_sim.lut_sim_len - g_sim.lut_sim_pos;
                    uint32_t n = rem < fr.bytes ? rem : fr.bytes;
                    if (n > 0u) {
                        memcpy(out.data,
                               g_sim.lut_sim_data + g_sim.lut_sim_pos, n);
                        g_sim.lut_sim_pos += n;
                    }
                    ++g_sim.lut_chunk_reads;
                    out.bytes = n;
                } else {
                    out.result = (uint32_t)FX_STALE;
                }
            } else if (subop == FX_FILE_CLOSE) {
                out.result = (uint32_t)FX_OK;
            } else if (subop == FX_FILE_DIRECTORY_OPEN) {
                g_sim.dir_next_idx = 0u;
                /* Match real fx_slot_pool_take(): 64-bit generation|index token! */
                out.value[0] = (UINT64_C(1) << 32) | 502u;
                out.result = (uint32_t)FX_OK;
            } else if (subop == FX_FILE_DIRECTORY_NEXT) {
                assert(req->arg[3] == ((UINT64_C(1) << 32) | 502u));
                if (g_sim.lut_list_sim_enabled && g_sim.dir_next_idx < 10u) {
                    FxFileDirectoryEntry ent;
                    memset(&ent, 0, sizeof(ent));
                    char tmp[32];
                    int tlen = snprintf(tmp, sizeof(tmp),
                                        "slog_%02u.cube", g_sim.dir_next_idx++);
                    for (int k = 0; k < tlen; ++k)
                        ent.name[k] = (uint16_t)(uint8_t)tmp[k];
                    memcpy(out.data, &ent, sizeof(ent));
                    out.bytes = (uint32_t)sizeof(ent);
                    out.result = (uint32_t)FX_OK;
                } else {
                    out.result = (uint32_t)FX_EMPTY;
                }
            } else if (subop == FX_FILE_DIRECTORY_CLOSE) {
                assert(req->arg[3] == ((UINT64_C(1) << 32) | 502u));
                out.result = (uint32_t)FX_OK;
            } else {
                out.result = (uint32_t)FX_CAPABILITY;
            }
        } else if (strcmp(b->name, FX_Z63_VIDEO_LOG_DISPLAY_BINDING) == 0) {
            if (subop == FX_Z63_VIDEO_LOG_DISPLAY_CLEAR)
                ++g_sim.display_clear_count;
        }
    }

    if (delay == 0u) {
        ex->reply = out;
    } else {
        g_sim.reply = out;
        g_sim.pending = 1;
        g_sim.ready_at = g_sim.now_ms + delay;
    }
}

static void run_scenario(int fail_target, int fail_count, uint64_t delay_ms,
                         int late_app_ready, uint32_t initial_gate,
                         int trigger_slog3, uint32_t gen) {
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.fail_target = fail_target;
    g_sim.fail_remaining = fail_count;
    g_sim.delay_ms = delay_ms;
    g_sim.late_app_ready = late_app_ready;
    g_sim.gate_on = initial_gate;

    FxServiceModule mod;
    memset(&mod, 0, sizeof(mod));
    mod.base.abi = FX_ABI;
    mod.base.bytes = (uint32_t)sizeof(mod);
    mod.service_abi = FX_SERVICE_ABI;
    mod.owner = 42u;
    mod.generation = gen;
    mod.exchange = &g_sim.exchange;

    int event_sent = 0;
    for (int tick = 0; tick < 800; ++tick) {
        mod.time_ms = g_sim.now_ms;
        pump_exchange();
        assert(fenestra_module_entry(&mod.base) == 0);
        pump_exchange();
        if (tick == 12) {
            assert(!g_sim.reg_log && g_sim.reg_va);
            assert(g_sim.va_place == FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST);
        }
        if (trigger_slog3 && !event_sent && g_sim.view_published && g_sim.log_handle == 9u) {
            g_sim.has_pending_event = 1;
            g_sim.pending_event_handle = g_sim.log_handle; /* videocol.gate */
            g_sim.pending_event_kind = FX_Z63_MENU2_CONTROL_TOGGLE;
            g_sim.pending_event_val = 1u;
            event_sent = 1;
        }
        g_sim.now_ms += 25u;
    }
    assert(g_sim.view_published);
    assert(g_sim.last_view.supported_logs == 0x7u);
    if (fail_target > 0 && fail_count > 0) {
        assert(g_sim.saw_diag_err);
        assert(strcmp(g_sim.saw_diag_svc, k_short[fail_target]) == 0);
        assert(g_sim.saw_diag_retry >= (uint32_t)fail_count);
    }
    if (trigger_slog3) {
        assert(g_sim.gate_on == 1u);
        assert(g_sim.gate_set_calls >= 1u);
        assert(g_sim.gate_persist_calls >= 1u);
    }
}

static void step_sim(FxServiceModule *mod, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        mod->time_ms = g_sim.now_ms;
        pump_exchange();
        assert(fenestra_module_entry(&mod->base) == 0);
        pump_exchange();
        g_sim.now_ms += 25u;
    }
}

static void run_log_roundtrip_and_rollback(uint32_t gen) {
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.gate_on = 1u;
    FxServiceModule mod;
    memset(&mod, 0, sizeof(mod));
    mod.base.abi = FX_ABI;
    mod.base.bytes = (uint32_t)sizeof(mod);
    mod.service_abi = FX_SERVICE_ABI;
    mod.owner = 42u;
    mod.generation = gen;
    mod.exchange = &g_sim.exchange;

    step_sim(&mod, 120);
    assert(g_sim.view_published);
    assert(g_sim.last_view.format_type == 3u);
    assert(g_sim.last_view.log_type == 0u);
    assert(g_sim.last_view.curve_active == 0u);
    assert(g_sim.last_diag.loops > 0u);

    /* 1) S-Log3 via 0x117 native Tone Mode UI command */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u;
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.log_selected == 1u);
    assert(g_sim.last_view.curve_active == 1u);
    assert(g_sim.last_diag.ui_cmd >= 1u);

    /* 2) Log3G10 */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u;
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 2u);
    assert(g_sim.last_view.log_selected == 1u);
    assert(g_sim.last_view.curve_active == 1u);

    /* 3) Back to N-Log */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 0u;
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 0u);
    assert(g_sim.last_view.curve_active == 0u);

    /* 4) S-Log3 again */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u;
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.log_selected == 1u);
    assert(g_sim.last_view.curve_active == 1u);

    /* 5) Back to N-Log, then force curve apply failure -> rolls back to 0 */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 0u;
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 0u);

    g_sim.fail_color_commit = 1;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u;
    step_sim(&mod, 120);
    assert(g_sim.last_view.log_type == 0u);
    assert(g_sim.last_view.curve_active == 0u);
    printf("PASS log_roundtrip_ft3_and_rollback (loops=%u m2=%u ui=%u rej=%u)\n",
           g_sim.last_diag.loops, g_sim.last_diag.m2_ev,
           g_sim.last_diag.ui_cmd, g_sim.last_diag.rej);

    /* 6) Unsupported format (file_type=2) must NOT livelock: reverts to 0,
     * sets log_error != 0, keeps gate_on == 1, and still accepts S-Log3 after
     * switching back to file_type=3. */
    g_sim.fail_color_commit = 0;
    g_sim.sim_file_type = 2u;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u;
    step_sim(&mod, 120);
    assert(g_sim.last_view.log_type == 0u);
    assert(g_sim.last_view.curve_active == 0u);
    assert(g_sim.last_view.log_error != 0u);
    assert(g_sim.gate_on == 1u);
    assert((g_sim.last_diag.flags & 0x20u) == 0u); /* cycle_requested cleared */

    g_sim.sim_file_type = 3u;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u;
    step_sim(&mod, 120);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.curve_active == 1u);
    printf("PASS ft2_no_livelock_then_ft3_slog3 (loops=%u m2=%u ui=%u)\n",
           g_sim.last_diag.loops, g_sim.last_diag.m2_ev, g_sim.last_diag.ui_cmd);

    /* 7) Switching S-Log3 -> Log3G10 with gate already ON must NOT call
     * gate_persist and must commit Log3G10 even if gate_persist would return
     * FX_BUSY (regression for real-camera DSC_3365 -> DSC_3366). */
    g_sim.gate_persist_calls = 0u;
    g_sim.fail_gate_persist = 1;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u;
    step_sim(&mod, 80);
    assert(g_sim.gate_persist_calls == 0u);
    assert(g_sim.last_view.log_type == 2u);
    assert(g_sim.last_view.curve_active == 1u);
    g_sim.fail_gate_persist = 0;
    printf("PASS slog3_to_log3g10_no_persist_block\n");

    /* 8) The camera refuses the commit while it records. The choice is kept,
     * tried again about once a second and in use when the clip is over. */
    g_sim.recording = 1;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u;
    uint64_t from = g_sim.now_ms;
    step_sim(&mod, 400);
    uint64_t seconds = (g_sim.now_ms - from) / 1000u;
    assert(g_sim.commit_refused >= 2u && g_sim.commit_refused <= seconds + 2u);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.curve_active == 0u);
    g_sim.recording = 0;
    step_sim(&mod, 200);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.curve_active == 1u);
    printf("PASS commit_waits_for_the_recording (refused=%u in %u s)\n",
           g_sim.commit_refused, (uint32_t)seconds);
}

static uint8_t *build_33_cube(uint32_t *out_len) {
    uint8_t *buf = (uint8_t *)malloc(1200000u);
    assert(buf != NULL);
    int pos = sprintf((char *)buf, "TITLE \"Test33\"\nLUT_3D_SIZE 33\n");
    for (int b = 0; b < 33; ++b) {
        for (int g = 0; g < 33; ++g) {
            for (int r = 0; r < 33; ++r) {
                pos += sprintf((char *)buf + pos, "%.6f %.6f %.6f\n",
                               (double)r / 32.0, (double)g / 32.0,
                               (double)b / 32.0);
            }
        }
    }
    *out_len = (uint32_t)pos;
    return buf;
}

static void run_bulk_lut_tests(uint32_t gen) {
    uint32_t cube_len = 0u;
    uint8_t *cube = build_33_cube(&cube_len);
    assert(cube_len > 900000u);

    /* Monitor commits the curve before loading the preview in 32 KiB blocks. */
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.gate_on = 1u;
    g_sim.lut_sim_enabled = 1;
    g_sim.lut_sim_route = 1u; /* VCL_VA_MODE_MONITOR */
    g_sim.lut_sim_data = cube;
    g_sim.lut_sim_len = cube_len;
    FxServiceModule mod;
    memset(&mod, 0, sizeof(mod));
    mod.base.abi = FX_ABI;
    mod.base.bytes = (uint32_t)sizeof(mod);
    mod.service_abi = FX_SERVICE_ABI;
    mod.owner = 42u;
    mod.generation = gen++;
    mod.exchange = &g_sim.exchange;
    step_sim(&mod, 80);
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u; /* Log3G10 */
    step_sim(&mod, 200);
    assert(g_sim.curve_committed_before_lut_done == 1);
    assert(g_sim.lut_bulk_reads == (cube_len + 32767u) / 32768u + 1u);
    assert(g_sim.lut_chunk_reads == 0u);
    assert(g_sim.last_view.log_type == 2u);
    assert(g_sim.last_view.curve_active == 1u);
    assert(g_sim.last_view.lut_active == 1u);
    assert(g_sim.last_view.lut_size == 33u);
    assert(g_sim.last_view.lut_error == 0u);
    assert(g_sim.va_staged_count >= 1u);
    assert(g_sim.sim_va_mode == 1u);
    printf("PASS bulk_lut_monitor_nonblocking (bytes=%u bulk_reads=%u va_staged=%u)\n",
           cube_len, g_sim.lut_bulk_reads, g_sim.va_staged_count);

    /* Case A2: Switch Log3G10 -> S-Log3 -> Log3G10: RAM cache must satisfy
     * the return switch with ZERO SD card .cube reads and ZERO extra parse. */
    uint32_t reads_before = g_sim.lut_bulk_reads;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u; /* S-Log3 */
    step_sim(&mod, 60);
    assert(g_sim.last_view.log_type == 1u);
    assert(g_sim.last_view.lut_active == 0u);
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u; /* Log3G10 again */
    step_sim(&mod, 80);
    assert(g_sim.lut_bulk_reads == reads_before);
    assert(g_sim.lut_chunk_reads == 0u);
    assert(g_sim.last_view.log_type == 2u);
    assert(g_sim.last_view.curve_active == 1u);
    assert(g_sim.last_view.lut_active == 1u);
    assert(g_sim.last_view.lut_error == 0u);
    printf("PASS bulk_lut_ram_cache_hit (reused with 0 extra reads)\n");

    /* Case B: BOTH route (3) + FX_FILE_READ_MODULE refused -> transparent
     * fallback to FX_FILE_READ (688 B) still loads the cube cleanly. */
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.gate_on = 1u;
    g_sim.lut_sim_enabled = 1;
    g_sim.lut_sim_route = 3u; /* VCL_VA_MODE_BOTH */
    g_sim.lut_refuse_bulk = 1;
    g_sim.lut_sim_data = cube;
    g_sim.lut_sim_len = cube_len;
    mod.generation = gen++;
    step_sim(&mod, 80);
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u;
    step_sim(&mod, 3200);
    assert(g_sim.lut_bulk_reads == 0u);
    assert(g_sim.lut_chunk_reads > 1000u);
    assert(g_sim.last_view.lut_active == 1u);
    assert(g_sim.last_view.lut_size == 33u);
    assert(g_sim.last_view.lut_error == 0u);
    assert(g_sim.va_staged_count >= 1u);
    printf("PASS bulk_lut_fallback_chunk (bytes=%u chunk_reads=%u)\n",
           cube_len, g_sim.lut_chunk_reads);

    free(cube);
}

static void run_lut_list_and_no_flash_test(uint32_t gen) {
    uint32_t cube_len = 0u;
    uint8_t *cube = build_33_cube(&cube_len);
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.gate_on = 1u;
    g_sim.lut_sim_enabled = 1;
    g_sim.lut_list_sim_enabled = 1;
    g_sim.lut_sim_route = 1u;
    g_sim.lut_sim_data = cube;
    g_sim.lut_sim_len = cube_len;
    FxServiceModule mod;
    memset(&mod, 0, sizeof(mod));
    mod.base.abi = FX_ABI;
    mod.base.bytes = (uint32_t)sizeof(mod);
    mod.service_abi = FX_SERVICE_ABI;
    mod.owner = 42u;
    mod.generation = gen;
    mod.exchange = &g_sim.exchange;

    /* Select S-Log3 first, then trigger scan -> expects 11 entries (Off + 10 files) via CONTROL_LIST. */
    step_sim(&mod, 120);
    assert(g_sim.file_handle != 0u);
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 1u; /* S-Log3 */
    step_sim(&mod, 120);
    assert(g_sim.last_view.log_type == 1u);

    g_sim.lut_list_packets = 0u;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SCAN;
    g_sim.pending_ui_arg0 = 1u;
    step_sim(&mod, 200);
    assert(g_sim.lut_list_total == 11u);
    assert(g_sim.lut_list_log == 1u);
    assert(g_sim.lut_list_packets >= 1u);
    assert(strcmp(g_sim.lut_list_names[1], "slog_00") == 0);
    assert(strcmp(g_sim.lut_list_names[10], "slog_09") == 0);

    /* Direct index select via CONTROL_LIST (10 -> slog_09.cube, bypassing 4-slot paging). */
    g_sim.lut_sim_pos = 0u;
    g_sim.va_staged_count = 0u;
    g_sim.has_pending_event = 1;
    g_sim.pending_event_handle = g_sim.file_handle;
    g_sim.pending_event_kind = FX_Z63_MENU2_CONTROL_LIST;
    g_sim.pending_event_val = 10u; /* 0=Off, 1..10 = files 0..9 */
    step_sim(&mod, 240);
    assert(g_sim.last_view.lut_selected == 1u);
    assert(g_sim.last_view.lut_file_idx == 9u);
    assert(strcmp(g_sim.last_view.file_name, "slog_09.cube") == 0);
    assert(g_sim.last_view.lut_active == 1u);
    assert(g_sim.va_staged_count >= 1u);

    /* Direct Off via CONTROL_LIST (0 -> Off). */
    g_sim.has_pending_event = 1;
    g_sim.pending_event_handle = g_sim.file_handle;
    g_sim.pending_event_kind = FX_Z63_MENU2_CONTROL_LIST;
    g_sim.pending_event_val = 0u;
    step_sim(&mod, 120);
    assert(g_sim.last_view.lut_selected == 0u);
    assert(g_sim.last_view.lut_active == 0u);

    /* S-Log3 -> Log3G10 must NOT call DISPLAY_CLEAR (no N-Log flash). */
    uint32_t clears_before = g_sim.display_clear_count;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 2u; /* Log3G10 */
    step_sim(&mod, 120);
    assert(g_sim.last_view.log_type == 2u);
    assert(g_sim.display_clear_count == clears_before);

    /* Log3G10 -> N-Log MUST clear display back to stock. */
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SELECT_LOG;
    g_sim.pending_ui_arg0 = 0u; /* N-Log */
    step_sim(&mod, 80);
    assert(g_sim.last_view.log_type == 0u);
    assert(g_sim.display_clear_count > clears_before);

    /* Replicate real camera fx_worker_pace_reply(): 100 ms sleep on FX_EMPTY.
     * Verify VCL_UI_PHASE_POLL is NEVER starved by gate_poll_at! */
    g_sim.lut_list_packets = 0u;
    g_sim.has_pending_ui_cmd = 1;
    g_sim.pending_ui_op = FX_Z63_VIDEO_COLOR_UI_SCAN;
    g_sim.pending_ui_arg0 = 1u;
    for (int t = 0; t < 200; ++t) {
        mod.time_ms = g_sim.now_ms;
        pump_exchange();
        assert(fenestra_module_entry(&mod.base) == 0);
        /* On FX_EMPTY reply, jump 100 ms like fx_worker_pace_reply(). */
        if (!g_sim.pending &&
            g_sim.exchange.reply.result == (uint32_t)FX_EMPTY &&
            g_sim.exchange.reply.sequence == g_sim.exchange.request.sequence)
            g_sim.now_ms += 100u;
        else
            g_sim.now_ms += 1u;
        if (g_sim.lut_list_packets >= 1u && g_sim.has_pending_ui_cmd == 0)
            break;
    }
    assert(g_sim.has_pending_ui_cmd == 0);
    assert(g_sim.last_diag.ui_cmd >= 1u);

    free(cube);
    printf("PASS lut_list_scroll_idx_and_no_nlog_flash (ui_cmd=%u)\n",
           g_sim.last_diag.ui_cmd);
}

/* A saved N-Log LUT must come back after a cold start on every route, with no
 * key pressed. Before 2026-12-24 the preview-only route read no file. */
static void run_nlog_cold_start_test(uint32_t gen) {
    uint32_t cube_len = 0u;
    uint8_t *cube = build_33_cube(&cube_len);
    /* 1..3 the routes; 4: preview while the camera is not on N-Log;
     * 5: the file cannot be read, which must end after one try */
    for (uint32_t turn = 1u; turn <= 5u; ++turn) {
        const uint32_t route = turn <= 3u ? turn : turn == 4u ? 1u : 3u;
        memset(&g_sim, 0, sizeof(g_sim));
        g_sim.gate_on = 1u;
        g_sim.lut_sim_enabled = 1;
        g_sim.lut_sim_nlog = 1;
        g_sim.lut_sim_route = route;
        g_sim.lut_sim_data = cube;
        g_sim.lut_sim_len = turn == 5u ? 64u : cube_len;
        g_sim.sim_sdr = turn == 4u;
        FxServiceModule mod;
        memset(&mod, 0, sizeof(mod));
        mod.base.abi = FX_ABI;
        mod.base.bytes = (uint32_t)sizeof(mod);
        mod.service_abi = FX_SERVICE_ABI;
        mod.owner = 42u;
        mod.generation = gen + turn;
        mod.exchange = &g_sim.exchange;
        step_sim(&mod, 400);
        assert(g_sim.last_view.log_type == 0u);
        if (turn > 3u) {
            assert(!g_sim.color_committed_once && !g_sim.va_staged_count);
            const uint32_t cfg = g_sim.lut_cfg_reads, cube_reads = g_sim.lut_bulk_reads;
            step_sim(&mod, 400);
            assert(g_sim.lut_cfg_reads == cfg && g_sim.lut_bulk_reads == cube_reads);
            printf("PASS nlog_cold_start left alone (%s)\n", turn == 4u ? "not N-Log" : "bad file");
            if (turn == 4u) {           /* the user turns N-Log on in the camera's own menu */
                g_sim.sim_sdr = 0;
                step_sim(&mod, 400);
                assert(g_sim.last_view.lut_active == 1u && g_sim.va_staged_count >= 1u);
                printf("PASS nlog_cold_start follows the tone\n");
            }
            continue;
        }
        assert(g_sim.last_view.lut_active == 1u);
        assert(g_sim.last_view.lut_error == 0u);
        assert((g_sim.va_staged_count >= 1u) == (route != 2u));
        assert(g_sim.commit_refused == 0u);
        printf("PASS nlog_cold_start route %u (reads=%u va=%u)\n", route,
               g_sim.lut_bulk_reads, g_sim.va_staged_count);
    }
    free(cube);
}

/* A new card has the feature off and the camera stays on N-Log: picking a
 * LUT file, or a route first, must work without a detour over S-Log3. */
static void run_nlog_first_choice_test(uint32_t gen) {
    uint32_t cube_len = 0u;
    uint8_t *cube = build_33_cube(&cube_len);
    for (uint32_t turn = 0u; turn < 3u; ++turn) {
        memset(&g_sim, 0, sizeof(g_sim));
        g_sim.lut_sim_enabled = 1;
        g_sim.lut_list_sim_enabled = 1;
        g_sim.lut_sim_nlog = 1;
        g_sim.lut_sim_route = 3u;
        g_sim.lut_sim_data = cube;
        g_sim.lut_sim_len = cube_len;
        FxServiceModule mod;
        memset(&mod, 0, sizeof(mod));
        mod.base.abi = FX_ABI;
        mod.base.bytes = (uint32_t)sizeof(mod);
        mod.service_abi = FX_SERVICE_ABI;
        mod.owner = 42u;
        mod.generation = gen + turn;
        mod.exchange = &g_sim.exchange;
        step_sim(&mod, 400);
        assert(!g_sim.gate_on && !g_sim.va_staged_count && !g_sim.color_committed_once);
        g_sim.has_pending_event = 1;
        if (turn == 2u) {                       /* "off" asks for nothing */
            g_sim.pending_event_handle = g_sim.file_handle;
            g_sim.pending_event_kind = FX_Z63_MENU2_CONTROL_LIST;
            step_sim(&mod, 400);
            assert(!g_sim.gate_on && !g_sim.color_committed_once);
            continue;
        }
        g_sim.pending_event_handle = turn ? 6u : g_sim.file_handle;
        g_sim.pending_event_kind = turn ? FX_Z63_MENU2_CONTROL_CHOICE : FX_Z63_MENU2_CONTROL_LIST;
        g_sim.pending_event_val = 1u;           /* the first file, or preview only */
        step_sim(&mod, 800);
        assert(g_sim.gate_on == 1u && g_sim.gate_persist_calls >= 1u);
        assert(g_sim.last_view.log_type == 0u && g_sim.last_view.lut_active == 1u);
        assert(g_sim.va_staged_count >= 1u);
        printf("PASS nlog_first_choice %s (file %s)\n", turn ? "route" : "file", g_sim.last_view.file_name);
    }
    free(cube);
}

static void run_stop_detaches_menus_test(uint32_t gen) {
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.gate_on = 1u;

    FxServiceModule mod;
    memset(&mod, 0, sizeof(mod));
    mod.base.abi = FX_ABI;
    mod.base.bytes = (uint32_t)sizeof(mod);
    mod.service_abi = FX_SERVICE_ABI;
    mod.owner = 42u;
    mod.generation = gen;
    mod.exchange = &g_sim.exchange;

    step_sim(&mod, 160);
    assert(g_sim.view_published);
    mod.event = FX_EVENT_STOP;
    step_sim(&mod, 240);

    assert(g_sim.menu2_unreg_calls > 0u);
    assert(g_sim.lifecycle_finish_calls > 0u);
    printf("PASS stop_detaches_menu_rows (m2_unreg=%u m3_unreg=%u finish=%u)\n",
           g_sim.menu2_unreg_calls, g_sim.menu3_unreg_calls,
           g_sim.lifecycle_finish_calls);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    uint32_t gen = 1u;
    for (int i = 0; i < 6; ++i) {
        run_scenario(i, 3, 0u, 0, 1u, 0, gen++);
        printf("PASS fail_recover_%s\n", k_short[i]);
    }
    run_scenario(-1, 0, 250u, 0, 1u, 0, gen++);
    printf("PASS latency_250ms\n");
    run_scenario(-1, 0, 500u, 0, 1u, 0, gen++);
    printf("PASS latency_500ms\n");
    run_scenario(-1, 0, 250u, 1, 0u, 1, gen++);
    printf("PASS late_app_ready_ar3_auto_enable_slog3\n");
    run_log_roundtrip_and_rollback(gen++);
    run_bulk_lut_tests(gen);
    gen += 4u;
    run_lut_list_and_no_flash_test(gen++);
    run_nlog_cold_start_test(gen);
    gen += 6u;
    run_nlog_first_choice_test(gen);
    run_stop_detaches_menus_test(gen + 3u);
    printf("ALL videocol resilience + bulk LUT scenarios passed\n");
    return 0;
}
