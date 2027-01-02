#include "pawn_proto.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool is_valid_id_str(const char *s, size_t max_len) {
    size_t i;
    if (s == NULL || s[0] == '\0') {
        return false;
    }
    for (i = 0; s[i] != '\0'; i++) {
        char c = s[i];
        if (i + 1u >= max_len) {
            return false;
        }
        /* Reject whitespace, '=', and control characters for unambiguous key=value framing */
        if ((unsigned char)c <= 0x20u || (unsigned char)c >= 0x7fu || c == '=') {
            return false;
        }
    }
    return true;
}

static bool copy_str_checked(char *dst, size_t cap, const char *src) {
    size_t len;
    if (dst == NULL || cap == 0u || src == NULL) {
        return false;
    }
    len = strlen(src);
    if (len >= cap) {
        return false;
    }
    memcpy(dst, src, len + 1u);
    return true;
}

static bool parse_bool(const char *val, bool *out) {
    if (strcmp(val, "1") == 0 || strcmp(val, "true") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(val, "0") == 0 || strcmp(val, "false") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool parse_u64(const char *val, uint64_t *out) {
    char *end = NULL;
    unsigned long long parsed;
    if (val == NULL || val[0] == '\0' || val[0] == '-' || val[0] == '+') {
        return false;
    }
    errno = 0;
    parsed = strtoull(val, &end, 10);
    if (errno != 0 || end == val || *end != '\0') {
        return false;
    }
    *out = (uint64_t)parsed;
    return true;
}

static bool parse_u32(const char *val, uint32_t *out) {
    uint64_t tmp = 0;
    if (!parse_u64(val, &tmp) || tmp > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)tmp;
    return true;
}

static bool parse_i32(const char *val, int32_t *out) {
    char *end = NULL;
    long parsed;
    if (val == NULL || val[0] == '\0' || is_ws(val[0])) {
        return false;
    }
    errno = 0;
    parsed = strtol(val, &end, 10);
    if (errno != 0 || end == val || *end != '\0' || parsed < INT32_MIN || parsed > INT32_MAX) {
        return false;
    }
    *out = (int32_t)parsed;
    return true;
}

static bool parse_cmd_type(const char *val, pawn_cmd_type_t *out) {
    if (strcmp(val, "status") == 0) {
        *out = PAWN_CMD_STATUS;
    } else if (strcmp(val, "ping") == 0) {
        *out = PAWN_CMD_PING;
    } else if (strcmp(val, "pair_bond") == 0) {
        *out = PAWN_CMD_PAIR_BOND;
    } else if (strcmp(val, "set_mic") == 0) {
        *out = PAWN_CMD_SET_MIC;
    } else if (strcmp(val, "set_audio_upload") == 0) {
        *out = PAWN_CMD_SET_AUDIO_UPLOAD;
    } else if (strcmp(val, "set_camera") == 0) {
        *out = PAWN_CMD_SET_CAMERA;
    } else if (strcmp(val, "set_mute") == 0) {
        *out = PAWN_CMD_SET_MUTE;
    } else if (strcmp(val, "camera_capture") == 0) {
        *out = PAWN_CMD_CAMERA_CAPTURE;
    } else if (strcmp(val, "pause") == 0) {
        *out = PAWN_CMD_PAUSE;
    } else if (strcmp(val, "resume") == 0) {
        *out = PAWN_CMD_RESUME;
    } else if (strcmp(val, "switch_context") == 0) {
        *out = PAWN_CMD_SWITCH_CONTEXT;
    } else if (strcmp(val, "play_emote") == 0) {
        *out = PAWN_CMD_PLAY_EMOTE;
    } else if (strcmp(val, "wheel_nudge") == 0) {
        *out = PAWN_CMD_WHEEL_NUDGE;
    } else if (strcmp(val, "chime") == 0) {
        *out = PAWN_CMD_CHIME;
    } else {
        return false;
    }
    return true;
}

static bool is_transient_cmd(pawn_cmd_type_t type) {
    return type == PAWN_CMD_PLAY_EMOTE ||
           type == PAWN_CMD_WHEEL_NUDGE ||
           type == PAWN_CMD_CHIME;
}

static uint64_t next_epoch(uint64_t current) {
    uint64_t n = current + 1u;
    if (n == 0u) {
        n = 1u;
    }
    return n;
}

static bool deadline_reached(uint64_t now_ms, uint64_t deadline_ms) {
    return (int64_t)(now_ms - deadline_ms) >= 0;
}

static int pause_priority(pawn_pause_source_t src) {
    switch (src) {
    case PAWN_PAUSE_HW_BTN:
    case PAWN_PAUSE_IMU_PICKUP:
        return 2;
    case PAWN_PAUSE_APP:
        return 1;
    case PAWN_PAUSE_NONE:
    default:
        return 0;
    }
}

static pawn_err_t write_resp(char *buf, size_t cap, size_t *out_len, int written) {
    if (buf == NULL || cap == 0u) {
        if (out_len != NULL) {
            *out_len = 0u;
        }
        return PAWN_ERR_BUFFER_TOO_SMALL;
    }
    if (written < 0 || (size_t)written >= cap) {
        buf[0] = '\0';
        if (out_len != NULL) {
            *out_len = 0u;
        }
        return PAWN_ERR_BUFFER_TOO_SMALL;
    }
    if (out_len != NULL) {
        *out_len = (size_t)written;
    }
    return PAWN_OK;
}

const char *pawn_err_code(pawn_err_t err) {
    switch (err) {
    case PAWN_OK:                    return "OK";
    case PAWN_ERR_INVALID_CMD:       return "E001";
    case PAWN_ERR_PAUSED:            return "E002";
    case PAWN_ERR_EXPIRED_OR_REPLAY: return "E003";
    case PAWN_ERR_UNAUTHORIZED:      return "E004";
    case PAWN_ERR_CONFIRM_REQUIRED:  return "E005";
    case PAWN_ERR_PAIRING_CLOSED:    return "E006";
    case PAWN_ERR_PRIVACY_GATED:     return "E007";
    case PAWN_ERR_TRANSPORT:         return "E008";
    case PAWN_ERR_CAMERA_DISABLED:   return "E009";
    case PAWN_ERR_BUFFER_TOO_SMALL:  return "E010";
    default:                         return "E001";
    }
}

const char *pawn_err_name(pawn_err_t err) {
    switch (err) {
    case PAWN_OK:                    return "ok";
    case PAWN_ERR_INVALID_CMD:       return "invalid_cmd";
    case PAWN_ERR_PAUSED:            return "paused";
    case PAWN_ERR_EXPIRED_OR_REPLAY: return "expired_or_replay";
    case PAWN_ERR_UNAUTHORIZED:      return "unauthorized_peer";
    case PAWN_ERR_CONFIRM_REQUIRED:  return "confirm_required";
    case PAWN_ERR_PAIRING_CLOSED:    return "pairing_window_closed";
    case PAWN_ERR_PRIVACY_GATED:     return "mic_capture_required";
    case PAWN_ERR_TRANSPORT:         return "transport_error";
    case PAWN_ERR_CAMERA_DISABLED:   return "camera_disabled";
    case PAWN_ERR_BUFFER_TOO_SMALL:  return "buffer_too_small";
    default:                         return "invalid_cmd";
    }
}

const char *pawn_pause_source_name(pawn_pause_source_t source) {
    switch (source) {
    case PAWN_PAUSE_NONE:       return "none";
    case PAWN_PAUSE_APP:        return "app";
    case PAWN_PAUSE_HW_BTN:     return "hw_btn";
    case PAWN_PAUSE_IMU_PICKUP: return "imu_pickup";
    default:                    return "none";
    }
}

const char *pawn_cmd_name(pawn_cmd_type_t type) {
    switch (type) {
    case PAWN_CMD_STATUS:           return "status";
    case PAWN_CMD_PING:             return "ping";
    case PAWN_CMD_PAIR_BOND:        return "pair_bond";
    case PAWN_CMD_SET_MIC:          return "set_mic";
    case PAWN_CMD_SET_AUDIO_UPLOAD: return "set_audio_upload";
    case PAWN_CMD_SET_CAMERA:       return "set_camera";
    case PAWN_CMD_SET_MUTE:         return "set_mute";
    case PAWN_CMD_CAMERA_CAPTURE:   return "camera_capture";
    case PAWN_CMD_PAUSE:            return "pause";
    case PAWN_CMD_RESUME:           return "resume";
    case PAWN_CMD_SWITCH_CONTEXT:   return "switch_context";
    case PAWN_CMD_PLAY_EMOTE:       return "play_emote";
    case PAWN_CMD_WHEEL_NUDGE:      return "wheel_nudge";
    case PAWN_CMD_CHIME:            return "chime";
    case PAWN_CMD_NONE:
    default:                        return "none";
    }
}

void pawn_init(pawn_ctx_t *ctx, const pawn_transport_t *transport, const pawn_hooks_t *hooks) {
    if (ctx == NULL) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    /* Explicit cold-start privacy & safety defaults */
    ctx->mic_capture = false;
    ctx->audio_upload = false;
    ctx->camera_enabled = false;
    ctx->paused = false;
    ctx->pause_reason = PAWN_PAUSE_NONE;
    ctx->muted = false;
    ctx->bonded = false;
    ctx->pairing_window_open = false;
    ctx->connected = false;
    ctx->session_epoch = 0u;
    ctx->has_last_seq = false;
    ctx->last_seq = 0u;
    ctx->context_gen = 0u;
    ctx->transport = transport;
    if (hooks != NULL) {
        ctx->hooks = *hooks;
    }
}

void pawn_tick(pawn_ctx_t *ctx, uint64_t now_ms) {
    if (ctx == NULL) {
        return;
    }
    if (ctx->pairing_window_open && deadline_reached(now_ms, ctx->pairing_window_deadline_ms)) {
        ctx->pairing_window_open = false;
        ctx->pairing_window_deadline_ms = 0u;
    }
}

void pawn_clear_transient_queue(pawn_ctx_t *ctx) {
    if (ctx == NULL) {
        return;
    }
    if (ctx->queue_count > 0u) {
        ctx->dropped_transient_count += (uint32_t)ctx->queue_count;
    }
    ctx->queue_head = 0u;
    ctx->queue_count = 0u;
    memset(ctx->queue, 0, sizeof(ctx->queue));
    if (ctx->hooks.on_clear_transient_queue != NULL) {
        ctx->hooks.on_clear_transient_queue(ctx->hooks.user_data);
    }
}

uint64_t pawn_on_connect(pawn_ctx_t *ctx) {
    if (ctx == NULL) {
        return 0u;
    }
    ctx->connected = true;
    ctx->session_epoch = next_epoch(ctx->session_epoch);
    ctx->has_last_seq = false;
    ctx->last_seq = 0u;
    pawn_clear_transient_queue(ctx);
    return ctx->session_epoch;
}

void pawn_on_disconnect(pawn_ctx_t *ctx) {
    if (ctx == NULL) {
        return;
    }
    ctx->connected = false;
    ctx->has_last_seq = false;
    ctx->last_seq = 0u;
    pawn_clear_transient_queue(ctx);
}

bool pawn_on_button_hold(pawn_ctx_t *ctx, uint64_t hold_ms, uint64_t now_ms) {
    if (ctx == NULL || hold_ms < PAWN_PAIR_HOLD_MS) {
        return false;
    }
    ctx->pairing_window_open = true;
    ctx->pairing_window_deadline_ms = now_ms + PAWN_PAIR_WINDOW_MS;
    return true;
}

void pawn_trigger_pause(pawn_ctx_t *ctx, pawn_pause_source_t source) {
    if (ctx == NULL || source == PAWN_PAUSE_NONE) {
        return;
    }
    ctx->paused = true;
    if (pause_priority(source) >= pause_priority(ctx->pause_reason)) {
        ctx->pause_reason = source;
    }
    pawn_clear_transient_queue(ctx);
    if (ctx->hooks.on_emergency_stop != NULL) {
        ctx->hooks.on_emergency_stop(ctx->hooks.user_data, ctx->pause_reason);
    }
}

pawn_err_t pawn_resume(pawn_ctx_t *ctx, bool confirm) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (!ctx->paused) {
        return PAWN_OK;
    }
    if ((ctx->pause_reason == PAWN_PAUSE_HW_BTN ||
         ctx->pause_reason == PAWN_PAUSE_IMU_PICKUP) && !confirm) {
        return PAWN_ERR_CONFIRM_REQUIRED;
    }
    ctx->paused = false;
    ctx->pause_reason = PAWN_PAUSE_NONE;
    return PAWN_OK;
}

pawn_err_t pawn_bond_peer(pawn_ctx_t *ctx, const char *peer_id, uint64_t now_ms) {
    bool owner_changed;
    if (ctx == NULL || !is_valid_id_str(peer_id, PAWN_PEER_ID_MAX)) {
        return PAWN_ERR_INVALID_CMD;
    }
    pawn_tick(ctx, now_ms);
    if (!ctx->pairing_window_open) {
        return PAWN_ERR_PAIRING_CLOSED;
    }
    owner_changed = ctx->bonded && (strcmp(ctx->bonded_peer, peer_id) != 0);
    if (!copy_str_checked(ctx->bonded_peer, sizeof(ctx->bonded_peer), peer_id)) {
        return PAWN_ERR_INVALID_CMD;
    }
    ctx->bonded = true;
    ctx->pairing_window_open = false;
    ctx->pairing_window_deadline_ms = 0u;
    if (owner_changed) {
        ctx->session_epoch = next_epoch(ctx->session_epoch);
        ctx->has_last_seq = false;
        ctx->last_seq = 0u;
        pawn_clear_transient_queue(ctx);
    }
    return PAWN_OK;
}

pawn_err_t pawn_set_mic(pawn_ctx_t *ctx, bool enabled) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (!enabled) {
        /* Atomically force audio_upload=false whenever mic_capture turns off */
        if (ctx->audio_upload) {
            ctx->audio_upload = false;
            if (ctx->hooks.on_set_audio_upload != NULL) {
                (void)ctx->hooks.on_set_audio_upload(ctx->hooks.user_data, false);
            }
        }
        ctx->mic_capture = false;
        if (ctx->hooks.on_set_mic != NULL) {
            (void)ctx->hooks.on_set_mic(ctx->hooks.user_data, false);
        }
        return PAWN_OK;
    }
    /* Do not report mic enabled before hardware hook confirms success */
    if (ctx->hooks.on_set_mic != NULL) {
        if (ctx->hooks.on_set_mic(ctx->hooks.user_data, true) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    ctx->mic_capture = true;
    return PAWN_OK;
}

pawn_err_t pawn_set_audio_upload(pawn_ctx_t *ctx, bool enabled) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (!enabled) {
        ctx->audio_upload = false;
        if (ctx->hooks.on_set_audio_upload != NULL) {
            (void)ctx->hooks.on_set_audio_upload(ctx->hooks.user_data, false);
        }
        return PAWN_OK;
    }
    if (!ctx->mic_capture) {
        return PAWN_ERR_PRIVACY_GATED;
    }
    if (ctx->hooks.on_set_audio_upload != NULL) {
        if (ctx->hooks.on_set_audio_upload(ctx->hooks.user_data, true) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    ctx->audio_upload = true;
    return PAWN_OK;
}

pawn_err_t pawn_set_camera(pawn_ctx_t *ctx, bool enabled) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (!enabled) {
        ctx->camera_enabled = false;
        if (ctx->hooks.on_set_camera != NULL) {
            (void)ctx->hooks.on_set_camera(ctx->hooks.user_data, false);
        }
        return PAWN_OK;
    }
    if (ctx->hooks.on_set_camera != NULL) {
        if (ctx->hooks.on_set_camera(ctx->hooks.user_data, true) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    ctx->camera_enabled = true;
    return PAWN_OK;
}

pawn_err_t pawn_set_mute(pawn_ctx_t *ctx, bool muted) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (ctx->hooks.on_set_mute != NULL) {
        if (ctx->hooks.on_set_mute(ctx->hooks.user_data, muted) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    ctx->muted = muted;
    return PAWN_OK;
}

pawn_err_t pawn_camera_capture(pawn_ctx_t *ctx) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (!ctx->camera_enabled) {
        return PAWN_ERR_CAMERA_DISABLED;
    }
    if (ctx->hooks.on_camera_capture != NULL) {
        if (ctx->hooks.on_camera_capture(ctx->hooks.user_data) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    ctx->camera_capture_count++;
    return PAWN_OK;
}

pawn_err_t pawn_switch_context(pawn_ctx_t *ctx, const char *campaign_id, const char *character_id) {
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (campaign_id != NULL && campaign_id[0] != '\0' &&
        !is_valid_id_str(campaign_id, PAWN_ID_MAX)) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (character_id != NULL && character_id[0] != '\0' &&
        !is_valid_id_str(character_id, PAWN_ID_MAX)) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (campaign_id != NULL) {
        (void)copy_str_checked(ctx->campaign_id, sizeof(ctx->campaign_id), campaign_id);
    } else {
        ctx->campaign_id[0] = '\0';
    }
    if (character_id != NULL) {
        (void)copy_str_checked(ctx->character_id, sizeof(ctx->character_id), character_id);
    } else {
        ctx->character_id[0] = '\0';
    }
    ctx->context_gen++;
    ctx->has_last_seq = false;
    ctx->last_seq = 0u;
    pawn_clear_transient_queue(ctx);
    return PAWN_OK;
}

static pawn_err_t validate_transient_cmd(const pawn_ctx_t *ctx, const pawn_cmd_t *cmd,
                                         uint64_t now_ms, uint64_t ref_ms, bool has_ref_ms) {
    if (!cmd->has_epoch || !cmd->has_seq || !cmd->has_ttl_ms) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (ctx->session_epoch == 0u || cmd->epoch != ctx->session_epoch) {
        return PAWN_ERR_EXPIRED_OR_REPLAY;
    }
    if (cmd->ttl_ms == 0u) {
        return PAWN_ERR_EXPIRED_OR_REPLAY;
    }
    if (has_ref_ms) {
        if (now_ms < ref_ms || (now_ms - ref_ms) >= (uint64_t)cmd->ttl_ms) {
            return PAWN_ERR_EXPIRED_OR_REPLAY;
        }
    }
    if (ctx->has_last_seq && cmd->seq <= ctx->last_seq) {
        return PAWN_ERR_EXPIRED_OR_REPLAY;
    }
    return PAWN_OK;
}

static pawn_err_t validate_transient_payload(const pawn_cmd_t *cmd) {
    if (cmd->type == PAWN_CMD_PLAY_EMOTE) {
        if (!is_valid_id_str(cmd->emote, PAWN_EMOTE_MAX)) {
            return PAWN_ERR_INVALID_CMD;
        }
    } else if (cmd->type == PAWN_CMD_WHEEL_NUDGE) {
        if (!cmd->has_wheel_left || !cmd->has_wheel_right || !cmd->has_dur_ms) {
            return PAWN_ERR_INVALID_CMD;
        }
        if (cmd->wheel_left < PAWN_WHEEL_MIN || cmd->wheel_left > PAWN_WHEEL_MAX ||
            cmd->wheel_right < PAWN_WHEEL_MIN || cmd->wheel_right > PAWN_WHEEL_MAX ||
            cmd->dur_ms == 0u || cmd->dur_ms > PAWN_WHEEL_DUR_MAX_MS) {
            return PAWN_ERR_INVALID_CMD;
        }
    } else if (cmd->type == PAWN_CMD_CHIME) {
        if (!is_valid_id_str(cmd->tone, PAWN_TONE_MAX)) {
            return PAWN_ERR_INVALID_CMD;
        }
    } else {
        return PAWN_ERR_INVALID_CMD;
    }
    return PAWN_OK;
}

static pawn_err_t exec_transient_checked(pawn_ctx_t *ctx, const pawn_cmd_t *cmd,
                                         uint64_t now_ms, uint64_t ref_ms, bool has_ref_ms,
                                         bool *suppressed_out) {
    pawn_err_t err;
    if (suppressed_out != NULL) {
        *suppressed_out = false;
    }
    if (ctx->paused) {
        return PAWN_ERR_PAUSED;
    }
    err = validate_transient_payload(cmd);
    if (err != PAWN_OK) {
        return err;
    }
    err = validate_transient_cmd(ctx, cmd, now_ms, ref_ms, has_ref_ms);
    if (err != PAWN_OK) {
        return err;
    }
    if (cmd->type == PAWN_CMD_PLAY_EMOTE) {
        if (ctx->hooks.on_play_emote != NULL &&
            ctx->hooks.on_play_emote(ctx->hooks.user_data, cmd->emote) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
        ctx->executed_emote_count++;
    } else if (cmd->type == PAWN_CMD_WHEEL_NUDGE) {
        if (ctx->hooks.on_wheel_nudge != NULL &&
            ctx->hooks.on_wheel_nudge(ctx->hooks.user_data, cmd->wheel_left,
                                      cmd->wheel_right, cmd->dur_ms) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
        ctx->executed_wheel_count++;
    } else if (cmd->type == PAWN_CMD_CHIME) {
        if (ctx->muted) {
            ctx->suppressed_chime_count++;
            if (suppressed_out != NULL) {
                *suppressed_out = true;
            }
        } else {
            if (ctx->hooks.on_chime != NULL &&
                ctx->hooks.on_chime(ctx->hooks.user_data, cmd->tone) != 0) {
                return PAWN_ERR_TRANSPORT;
            }
            ctx->executed_chime_count++;
        }
    }
    ctx->last_seq = cmd->seq;
    ctx->has_last_seq = true;
    return PAWN_OK;
}

pawn_err_t pawn_enqueue_transient(pawn_ctx_t *ctx, const pawn_cmd_t *cmd, uint64_t now_ms) {
    pawn_err_t err;
    size_t tail;
    if (ctx == NULL || cmd == NULL || !is_transient_cmd(cmd->type)) {
        return PAWN_ERR_INVALID_CMD;
    }
    if (ctx->paused) {
        return PAWN_ERR_PAUSED;
    }
    err = validate_transient_payload(cmd);
    if (err != PAWN_OK) {
        return err;
    }
    err = validate_transient_cmd(ctx, cmd, now_ms, cmd->sent_ms, cmd->has_sent_ms);
    if (err != PAWN_OK) {
        return err;
    }
    if (ctx->queue_count >= PAWN_TRANSIENT_QUEUE_CAP) {
        return PAWN_ERR_BUFFER_TOO_SMALL;
    }
    tail = (ctx->queue_head + ctx->queue_count) % PAWN_TRANSIENT_QUEUE_CAP;
    ctx->queue[tail].cmd = *cmd;
    ctx->queue[tail].epoch = ctx->session_epoch;
    ctx->queue[tail].context_gen = ctx->context_gen;
    ctx->queue[tail].enqueued_ms = now_ms;
    ctx->queue_count++;
    return PAWN_OK;
}

pawn_err_t pawn_pop_and_exec_transient(pawn_ctx_t *ctx, uint64_t now_ms, bool *executed) {
    pawn_transient_item_t item;
    pawn_err_t err;
    uint64_t ref_ms;
    if (executed != NULL) {
        *executed = false;
    }
    if (ctx == NULL || ctx->queue_count == 0u) {
        return PAWN_OK;
    }
    item = ctx->queue[ctx->queue_head];
    ctx->queue_head = (ctx->queue_head + 1u) % PAWN_TRANSIENT_QUEUE_CAP;
    ctx->queue_count--;

    if (item.epoch != ctx->session_epoch || item.context_gen != ctx->context_gen) {
        ctx->dropped_transient_count++;
        return PAWN_ERR_EXPIRED_OR_REPLAY;
    }
    ref_ms = item.cmd.has_sent_ms ? item.cmd.sent_ms : item.enqueued_ms;
    err = exec_transient_checked(ctx, &item.cmd, now_ms, ref_ms, true, NULL);
    if (err == PAWN_OK) {
        if (executed != NULL) {
            *executed = true;
        }
    } else {
        ctx->dropped_transient_count++;
    }
    return err;
}

pawn_err_t pawn_parse_frame(const char *frame, size_t len, pawn_cmd_t *out) {
    char buf[PAWN_FRAME_MAX];
    char *p;
    if (frame == NULL || out == NULL || len == 0u || len >= sizeof(buf)) {
        return PAWN_ERR_INVALID_CMD;
    }
    memcpy(buf, frame, len);
    buf[len] = '\0';
    memset(out, 0, sizeof(*out));

    p = buf;
    while (*p != '\0') {
        char *tok;
        char *eq;
        char *val;

        while (*p != '\0' && is_ws(*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        tok = p;
        while (*p != '\0' && !is_ws(*p)) {
            p++;
        }
        if (*p != '\0') {
            *p = '\0';
            p++;
        }

        eq = strchr(tok, '=');
        if (eq == NULL || eq == tok || eq[1] == '\0') {
            return PAWN_ERR_INVALID_CMD;
        }
        *eq = '\0';
        val = eq + 1;

        if (strcmp(tok, "cmd") == 0) {
            if (out->type != PAWN_CMD_NONE || !parse_cmd_type(val, &out->type)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else if (strcmp(tok, "peer") == 0) {
            if (!is_valid_id_str(val, PAWN_PEER_ID_MAX) ||
                !copy_str_checked(out->peer_id, sizeof(out->peer_id), val)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_peer_id = true;
        } else if (strcmp(tok, "val") == 0) {
            if (!parse_bool(val, &out->bool_val)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_bool_val = true;
        } else if (strcmp(tok, "confirm") == 0) {
            if (!parse_bool(val, &out->confirm)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else if (strcmp(tok, "epoch") == 0) {
            if (!parse_u64(val, &out->epoch)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_epoch = true;
        } else if (strcmp(tok, "seq") == 0) {
            if (!parse_u32(val, &out->seq)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_seq = true;
        } else if (strcmp(tok, "ttl_ms") == 0) {
            if (!parse_u32(val, &out->ttl_ms)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_ttl_ms = true;
        } else if (strcmp(tok, "sent_ms") == 0) {
            if (!parse_u64(val, &out->sent_ms)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_sent_ms = true;
        } else if (strcmp(tok, "emote") == 0) {
            if (!is_valid_id_str(val, PAWN_EMOTE_MAX) ||
                !copy_str_checked(out->emote, sizeof(out->emote), val)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else if (strcmp(tok, "tone") == 0) {
            if (!is_valid_id_str(val, PAWN_TONE_MAX) ||
                !copy_str_checked(out->tone, sizeof(out->tone), val)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else if (strcmp(tok, "left") == 0) {
            if (!parse_i32(val, &out->wheel_left)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_wheel_left = true;
        } else if (strcmp(tok, "right") == 0) {
            if (!parse_i32(val, &out->wheel_right)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_wheel_right = true;
        } else if (strcmp(tok, "dur_ms") == 0) {
            if (!parse_u32(val, &out->dur_ms)) {
                return PAWN_ERR_INVALID_CMD;
            }
            out->has_dur_ms = true;
        } else if (strcmp(tok, "campaign") == 0) {
            if (!is_valid_id_str(val, PAWN_ID_MAX) ||
                !copy_str_checked(out->campaign_id, sizeof(out->campaign_id), val)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else if (strcmp(tok, "char") == 0) {
            if (!is_valid_id_str(val, PAWN_ID_MAX) ||
                !copy_str_checked(out->character_id, sizeof(out->character_id), val)) {
                return PAWN_ERR_INVALID_CMD;
            }
        } else {
            return PAWN_ERR_INVALID_CMD;
        }
    }

    if (out->type == PAWN_CMD_NONE) {
        return PAWN_ERR_INVALID_CMD;
    }
    return PAWN_OK;
}

pawn_err_t pawn_format_error(pawn_err_t err, char *buf, size_t cap, size_t *out_len) {
    int n = snprintf(buf, cap, "ok=0 err=%s msg=%s", pawn_err_code(err), pawn_err_name(err));
    return write_resp(buf, cap, out_len, n);
}

pawn_err_t pawn_format_status(const pawn_ctx_t *ctx, char *buf, size_t cap, size_t *out_len) {
    int n;
    if (ctx == NULL) {
        return PAWN_ERR_INVALID_CMD;
    }
    n = snprintf(buf, cap,
                 "ok=1 epoch=%llu ctx_gen=%u bonded=%d mic=%d upload=%d cam=%d "
                 "paused=%d pause_src=%s muted=%d pair_win=%d last_seq=%u q_len=%lu",
                 (unsigned long long)ctx->session_epoch,
                 ctx->context_gen,
                 ctx->bonded ? 1 : 0,
                 ctx->mic_capture ? 1 : 0,
                 ctx->audio_upload ? 1 : 0,
                 ctx->camera_enabled ? 1 : 0,
                 ctx->paused ? 1 : 0,
                 pawn_pause_source_name(ctx->pause_reason),
                 ctx->muted ? 1 : 0,
                 ctx->pairing_window_open ? 1 : 0,
                 ctx->last_seq,
                 (unsigned long)ctx->queue_count);
    return write_resp(buf, cap, out_len, n);
}

static pawn_err_t format_ok_cmd(const pawn_ctx_t *ctx, pawn_cmd_type_t type, bool suppressed,
                                char *buf, size_t cap, size_t *out_len) {
    int n = snprintf(buf, cap,
                     "ok=1 cmd=%s epoch=%llu ctx_gen=%u mic=%d upload=%d cam=%d "
                     "paused=%d pause_src=%s muted=%d suppressed=%d",
                     pawn_cmd_name(type),
                     (unsigned long long)ctx->session_epoch,
                     ctx->context_gen,
                     ctx->mic_capture ? 1 : 0,
                     ctx->audio_upload ? 1 : 0,
                     ctx->camera_enabled ? 1 : 0,
                     ctx->paused ? 1 : 0,
                     pawn_pause_source_name(ctx->pause_reason),
                     ctx->muted ? 1 : 0,
                     suppressed ? 1 : 0);
    return write_resp(buf, cap, out_len, n);
}

static const char *resolve_peer_id(const char *transport_peer_id, const pawn_cmd_t *cmd,
                                   bool *spoof_mismatch) {
    bool has_transport = (transport_peer_id != NULL && transport_peer_id[0] != '\0');
    *spoof_mismatch = false;
    if (has_transport) {
        /* Transport-authenticated peer identity always wins over frame payload */
        if (cmd->has_peer_id && strcmp(transport_peer_id, cmd->peer_id) != 0) {
            *spoof_mismatch = true;
            return NULL;
        }
        return transport_peer_id;
    }
    return cmd->has_peer_id ? cmd->peer_id : NULL;
}

pawn_err_t pawn_exec_cmd(pawn_ctx_t *ctx, const char *transport_peer_id,
                         const pawn_cmd_t *cmd, uint64_t now_ms,
                         char *resp_buf, size_t resp_cap, size_t *resp_len) {
    pawn_err_t err = PAWN_OK;
    bool spoof_mismatch = false;
    bool suppressed = false;
    const char *peer_id;

    if (ctx == NULL || cmd == NULL) {
        if (resp_buf != NULL && resp_cap > 0u) {
            (void)pawn_format_error(PAWN_ERR_INVALID_CMD, resp_buf, resp_cap, resp_len);
        }
        return PAWN_ERR_INVALID_CMD;
    }

    pawn_tick(ctx, now_ms);
    peer_id = resolve_peer_id(transport_peer_id, cmd, &spoof_mismatch);
    if (spoof_mismatch) {
        err = PAWN_ERR_UNAUTHORIZED;
        goto reply;
    }

    if (cmd->type == PAWN_CMD_PAIR_BOND) {
        err = pawn_bond_peer(ctx, peer_id, now_ms);
        goto reply;
    }

    /* Single-owner BLE bonding lock enforced for all non-pairing commands */
    if (!ctx->bonded || peer_id == NULL || strcmp(peer_id, ctx->bonded_peer) != 0) {
        err = PAWN_ERR_UNAUTHORIZED;
        goto reply;
    }

    switch (cmd->type) {
    case PAWN_CMD_STATUS:
        if (resp_buf != NULL && resp_cap > 0u) {
            pawn_err_t fmt_err = pawn_format_status(ctx, resp_buf, resp_cap, resp_len);
            return fmt_err == PAWN_OK ? PAWN_OK : fmt_err;
        }
        return PAWN_OK;

    case PAWN_CMD_PING:
        err = PAWN_OK;
        break;

    case PAWN_CMD_SET_MIC:
        if (!cmd->has_bool_val) {
            err = PAWN_ERR_INVALID_CMD;
        } else {
            err = pawn_set_mic(ctx, cmd->bool_val);
        }
        break;

    case PAWN_CMD_SET_AUDIO_UPLOAD:
        if (!cmd->has_bool_val) {
            err = PAWN_ERR_INVALID_CMD;
        } else {
            err = pawn_set_audio_upload(ctx, cmd->bool_val);
        }
        break;

    case PAWN_CMD_SET_CAMERA:
        if (!cmd->has_bool_val) {
            err = PAWN_ERR_INVALID_CMD;
        } else {
            err = pawn_set_camera(ctx, cmd->bool_val);
        }
        break;

    case PAWN_CMD_SET_MUTE:
        if (!cmd->has_bool_val) {
            err = PAWN_ERR_INVALID_CMD;
        } else {
            err = pawn_set_mute(ctx, cmd->bool_val);
        }
        break;

    case PAWN_CMD_CAMERA_CAPTURE:
        err = pawn_camera_capture(ctx);
        break;

    case PAWN_CMD_PAUSE:
        pawn_trigger_pause(ctx, PAWN_PAUSE_APP);
        err = PAWN_OK;
        break;

    case PAWN_CMD_RESUME:
        err = pawn_resume(ctx, cmd->confirm);
        break;

    case PAWN_CMD_SWITCH_CONTEXT:
        err = pawn_switch_context(ctx, cmd->campaign_id, cmd->character_id);
        break;

    case PAWN_CMD_PLAY_EMOTE:
    case PAWN_CMD_WHEEL_NUDGE:
    case PAWN_CMD_CHIME:
        err = exec_transient_checked(ctx, cmd, now_ms, cmd->sent_ms,
                                     cmd->has_sent_ms, &suppressed);
        break;

    case PAWN_CMD_NONE:
    default:
        err = PAWN_ERR_INVALID_CMD;
        break;
    }

reply:
    if (resp_buf != NULL && resp_cap > 0u) {
        if (err == PAWN_OK) {
            (void)format_ok_cmd(ctx, cmd->type, suppressed, resp_buf, resp_cap, resp_len);
        } else {
            (void)pawn_format_error(err, resp_buf, resp_cap, resp_len);
        }
    }
    return err;
}

pawn_err_t pawn_handle_frame(pawn_ctx_t *ctx, const char *transport_peer_id,
                             const char *frame, size_t frame_len, uint64_t now_ms,
                             char *resp_buf, size_t resp_cap, size_t *resp_len) {
    pawn_cmd_t cmd;
    pawn_err_t err = pawn_parse_frame(frame, frame_len, &cmd);
    if (err != PAWN_OK) {
        if (resp_buf != NULL && resp_cap > 0u) {
            (void)pawn_format_error(err, resp_buf, resp_cap, resp_len);
        }
        return err;
    }
    return pawn_exec_cmd(ctx, transport_peer_id, &cmd, now_ms, resp_buf, resp_cap, resp_len);
}

pawn_err_t pawn_poll_transport(pawn_ctx_t *ctx) {
    char peer[PAWN_PEER_ID_MAX];
    char rx[PAWN_FRAME_MAX];
    char tx[PAWN_FRAME_MAX];
    size_t rx_len = 0u;
    size_t tx_len = 0u;
    uint64_t now_ms = 0u;
    int rc;
    pawn_err_t exec_err;

    if (ctx == NULL || ctx->transport == NULL || ctx->transport->recv == NULL) {
        return PAWN_ERR_TRANSPORT;
    }
    if (ctx->transport->now_ms != NULL) {
        now_ms = ctx->transport->now_ms(ctx->transport->user_data);
    }
    pawn_tick(ctx, now_ms);

    peer[0] = '\0';
    rc = ctx->transport->recv(ctx->transport->user_data, peer, sizeof(peer),
                              rx, sizeof(rx) - 1u, &rx_len);
    if (rc < 0) {
        return PAWN_ERR_TRANSPORT;
    }
    if (rc == 0 || rx_len == 0u) {
        return PAWN_OK;
    }
    rx[rx_len] = '\0';

    exec_err = pawn_handle_frame(ctx, peer[0] != '\0' ? peer : NULL,
                                 rx, rx_len, now_ms, tx, sizeof(tx), &tx_len);
    if (ctx->transport->send != NULL && tx_len > 0u) {
        if (ctx->transport->send(ctx->transport->user_data, peer, tx, tx_len) != 0) {
            return PAWN_ERR_TRANSPORT;
        }
    }
    return exec_err;
}
