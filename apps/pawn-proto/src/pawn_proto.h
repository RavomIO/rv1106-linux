#ifndef PAWN_PROTO_H
#define PAWN_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Protocol & state constants */
#define PAWN_PEER_ID_MAX         64u
#define PAWN_ID_MAX              64u
#define PAWN_EMOTE_MAX           32u
#define PAWN_TONE_MAX            32u
#define PAWN_FRAME_MAX           512u
#define PAWN_TRANSIENT_QUEUE_CAP 8u

#define PAWN_PAIR_HOLD_MS        5000u
#define PAWN_PAIR_WINDOW_MS      60000u
#define PAWN_WHEEL_MIN           (-100)
#define PAWN_WHEEL_MAX           100
#define PAWN_WHEEL_DUR_MAX_MS    5000u

/* Error codes (wire strings E001..E010) */
typedef enum pawn_err {
    PAWN_OK = 0,
    PAWN_ERR_INVALID_CMD       = 1,  /* E001: malformed frame / bad args */
    PAWN_ERR_PAUSED            = 2,  /* E002: actuator/wheel rejected while paused */
    PAWN_ERR_EXPIRED_OR_REPLAY = 3,  /* E003: epoch mismatch, expired TTL, or replay seq */
    PAWN_ERR_UNAUTHORIZED      = 4,  /* E004: unbonded or non-owner peer */
    PAWN_ERR_CONFIRM_REQUIRED  = 5,  /* E005: HW/IMU pause resume requires confirm=1 */
    PAWN_ERR_PAIRING_CLOSED    = 6,  /* E006: pairing window not open */
    PAWN_ERR_PRIVACY_GATED     = 7,  /* E007: audio_upload requires mic_capture=true */
    PAWN_ERR_TRANSPORT         = 8,  /* E008: transport/hardware hook failure */
    PAWN_ERR_CAMERA_DISABLED   = 9,  /* E009: camera capture rejected while disabled */
    PAWN_ERR_BUFFER_TOO_SMALL  = 10  /* E010: output buffer insufficient */
} pawn_err_t;

/* Authoritative safety pause sources */
typedef enum pawn_pause_source {
    PAWN_PAUSE_NONE       = 0,
    PAWN_PAUSE_APP        = 1,
    PAWN_PAUSE_HW_BTN     = 2,
    PAWN_PAUSE_IMU_PICKUP = 3
} pawn_pause_source_t;

/* Supported command types */
typedef enum pawn_cmd_type {
    PAWN_CMD_NONE = 0,
    PAWN_CMD_STATUS,
    PAWN_CMD_PING,
    PAWN_CMD_PAIR_BOND,
    PAWN_CMD_SET_MIC,
    PAWN_CMD_SET_AUDIO_UPLOAD,
    PAWN_CMD_SET_CAMERA,
    PAWN_CMD_SET_MUTE,
    PAWN_CMD_CAMERA_CAPTURE,
    PAWN_CMD_PAUSE,
    PAWN_CMD_RESUME,
    PAWN_CMD_SWITCH_CONTEXT,
    PAWN_CMD_PLAY_EMOTE,
    PAWN_CMD_WHEEL_NUDGE,
    PAWN_CMD_CHIME
} pawn_cmd_type_t;

/* Parsed command frame */
typedef struct pawn_cmd {
    pawn_cmd_type_t type;
    char peer_id[PAWN_PEER_ID_MAX];
    bool has_peer_id;

    bool bool_val;
    bool has_bool_val;
    bool confirm;

    uint64_t epoch;
    bool has_epoch;
    uint32_t seq;
    bool has_seq;
    uint32_t ttl_ms;
    bool has_ttl_ms;
    uint64_t sent_ms;
    bool has_sent_ms;

    char emote[PAWN_EMOTE_MAX];
    char tone[PAWN_TONE_MAX];

    int32_t wheel_left;
    int32_t wheel_right;
    uint32_t dur_ms;
    bool has_wheel_left;
    bool has_wheel_right;
    bool has_dur_ms;

    char campaign_id[PAWN_ID_MAX];
    char character_id[PAWN_ID_MAX];
} pawn_cmd_t;

/* Queued transient command entry */
typedef struct pawn_transient_item {
    pawn_cmd_t cmd;
    uint64_t epoch;
    uint32_t context_gen;
    uint64_t enqueued_ms;
} pawn_transient_item_t;

/* Transport abstraction (V1 BLE / LAN-WS, V2 hub relay, mock) */
typedef struct pawn_transport {
    const char *name;
    void *user_data;
    int (*send)(void *user_data, const char *peer_id, const char *buf, size_t len);
    int (*recv)(void *user_data, char *peer_out, size_t peer_cap,
                char *buf_out, size_t buf_cap, size_t *out_len);
    uint64_t (*now_ms)(void *user_data);
    void (*disconnect)(void *user_data, const char *peer_id);
} pawn_transport_t;

/* Hardware / side-effect hooks (optional; return 0 on success, non-zero on failure) */
typedef struct pawn_hooks {
    void *user_data;
    int (*on_set_mic)(void *user_data, bool enabled);
    int (*on_set_audio_upload)(void *user_data, bool enabled);
    int (*on_set_camera)(void *user_data, bool enabled);
    int (*on_set_mute)(void *user_data, bool muted);
    int (*on_camera_capture)(void *user_data);
    int (*on_play_emote)(void *user_data, const char *emote);
    int (*on_wheel_nudge)(void *user_data, int32_t left, int32_t right, uint32_t dur_ms);
    int (*on_chime)(void *user_data, const char *tone);
    void (*on_emergency_stop)(void *user_data, pawn_pause_source_t source);
    void (*on_clear_transient_queue)(void *user_data);
} pawn_hooks_t;

/* Pawn control protocol state machine context */
typedef struct pawn_ctx {
    /* Privacy switches (cold-start: all false) */
    bool mic_capture;
    bool audio_upload;
    bool camera_enabled;

    /* Safety & audio state (cold-start: all false) */
    bool paused;
    pawn_pause_source_t pause_reason;
    bool muted;

    /* Single-owner BLE bonding lock */
    bool bonded;
    char bonded_peer[PAWN_PEER_ID_MAX];
    bool pairing_window_open;
    uint64_t pairing_window_deadline_ms;

    /* Connection & replay-prevention epoch */
    bool connected;
    uint64_t session_epoch;
    uint32_t last_seq;
    bool has_last_seq;

    /* Character / campaign context */
    uint32_t context_gen;
    char campaign_id[PAWN_ID_MAX];
    char character_id[PAWN_ID_MAX];

    /* Bounded transient queue */
    pawn_transient_item_t queue[PAWN_TRANSIENT_QUEUE_CAP];
    size_t queue_head;
    size_t queue_count;
    uint32_t dropped_transient_count;

    /* Counters for observability */
    uint32_t executed_emote_count;
    uint32_t executed_wheel_count;
    uint32_t executed_chime_count;
    uint32_t suppressed_chime_count;
    uint32_t camera_capture_count;

    /* Pluggable transport & hardware hooks */
    const pawn_transport_t *transport;
    pawn_hooks_t hooks;
} pawn_ctx_t;

/* Lifecycle & clock */
void pawn_init(pawn_ctx_t *ctx, const pawn_transport_t *transport, const pawn_hooks_t *hooks);
void pawn_tick(pawn_ctx_t *ctx, uint64_t now_ms);
uint64_t pawn_on_connect(pawn_ctx_t *ctx);
void pawn_on_disconnect(pawn_ctx_t *ctx);

/* Physical button & safety controls */
bool pawn_on_button_hold(pawn_ctx_t *ctx, uint64_t hold_ms, uint64_t now_ms);
void pawn_trigger_pause(pawn_ctx_t *ctx, pawn_pause_source_t source);
pawn_err_t pawn_resume(pawn_ctx_t *ctx, bool confirm);

/* Bonding & privacy controls (local/authorized APIs) */
pawn_err_t pawn_bond_peer(pawn_ctx_t *ctx, const char *peer_id, uint64_t now_ms);
pawn_err_t pawn_set_mic(pawn_ctx_t *ctx, bool enabled);
pawn_err_t pawn_set_audio_upload(pawn_ctx_t *ctx, bool enabled);
pawn_err_t pawn_set_camera(pawn_ctx_t *ctx, bool enabled);
pawn_err_t pawn_set_mute(pawn_ctx_t *ctx, bool muted);
pawn_err_t pawn_camera_capture(pawn_ctx_t *ctx);
pawn_err_t pawn_switch_context(pawn_ctx_t *ctx, const char *campaign_id, const char *character_id);

/* Transient queue helpers */
void pawn_clear_transient_queue(pawn_ctx_t *ctx);
pawn_err_t pawn_enqueue_transient(pawn_ctx_t *ctx, const pawn_cmd_t *cmd, uint64_t now_ms);
pawn_err_t pawn_pop_and_exec_transient(pawn_ctx_t *ctx, uint64_t now_ms, bool *executed);

/* Wire protocol parse / execute / serialize */
pawn_err_t pawn_parse_frame(const char *frame, size_t len, pawn_cmd_t *out);
pawn_err_t pawn_exec_cmd(pawn_ctx_t *ctx, const char *transport_peer_id,
                         const pawn_cmd_t *cmd, uint64_t now_ms,
                         char *resp_buf, size_t resp_cap, size_t *resp_len);
pawn_err_t pawn_handle_frame(pawn_ctx_t *ctx, const char *transport_peer_id,
                             const char *frame, size_t frame_len, uint64_t now_ms,
                             char *resp_buf, size_t resp_cap, size_t *resp_len);
pawn_err_t pawn_poll_transport(pawn_ctx_t *ctx);

/* String helpers */
const char *pawn_err_code(pawn_err_t err);
const char *pawn_err_name(pawn_err_t err);
const char *pawn_pause_source_name(pawn_pause_source_t source);
const char *pawn_cmd_name(pawn_cmd_type_t type);
pawn_err_t pawn_format_status(const pawn_ctx_t *ctx, char *buf, size_t cap, size_t *out_len);
pawn_err_t pawn_format_error(pawn_err_t err, char *buf, size_t cap, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif /* PAWN_PROTO_H */
