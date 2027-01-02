#include "pawn_proto.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct mock_state {
    int mic_calls;
    bool last_mic;
    bool fail_next_mic;

    int upload_calls;
    bool last_upload;

    int cam_calls;
    bool last_cam;
    bool fail_next_cam;

    int snap_calls;
    int mute_calls;
    bool last_mute;

    int emote_calls;
    char last_emote[PAWN_EMOTE_MAX];

    int wheel_calls;
    int32_t last_left;
    int32_t last_right;
    uint32_t last_dur;

    int chime_calls;
    char last_tone[PAWN_TONE_MAX];

    int estop_calls;
    pawn_pause_source_t last_estop_src;

    int clear_queue_calls;

    /* Mock transport */
    uint64_t now_ms;
    char rx_peer[PAWN_PEER_ID_MAX];
    char rx_buf[PAWN_FRAME_MAX];
    size_t rx_len;
    char tx_buf[PAWN_FRAME_MAX];
    size_t tx_len;
    int tx_calls;
} mock_state_t;

static int hook_set_mic(void *ud, bool en) {
    mock_state_t *m = (mock_state_t *)ud;
    if (m->fail_next_mic) {
        m->fail_next_mic = false;
        return -1;
    }
    m->mic_calls++;
    m->last_mic = en;
    return 0;
}

static int hook_set_upload(void *ud, bool en) {
    mock_state_t *m = (mock_state_t *)ud;
    m->upload_calls++;
    m->last_upload = en;
    return 0;
}

static int hook_set_cam(void *ud, bool en) {
    mock_state_t *m = (mock_state_t *)ud;
    if (m->fail_next_cam) {
        m->fail_next_cam = false;
        return -1;
    }
    m->cam_calls++;
    m->last_cam = en;
    return 0;
}

static int hook_set_mute(void *ud, bool muted) {
    mock_state_t *m = (mock_state_t *)ud;
    m->mute_calls++;
    m->last_mute = muted;
    return 0;
}

static int hook_snap(void *ud) {
    mock_state_t *m = (mock_state_t *)ud;
    m->snap_calls++;
    return 0;
}

static int hook_emote(void *ud, const char *emote) {
    mock_state_t *m = (mock_state_t *)ud;
    m->emote_calls++;
    strncpy(m->last_emote, emote, sizeof(m->last_emote) - 1u);
    m->last_emote[sizeof(m->last_emote) - 1u] = '\0';
    return 0;
}

static int hook_wheel(void *ud, int32_t left, int32_t right, uint32_t dur_ms) {
    mock_state_t *m = (mock_state_t *)ud;
    m->wheel_calls++;
    m->last_left = left;
    m->last_right = right;
    m->last_dur = dur_ms;
    return 0;
}

static int hook_chime(void *ud, const char *tone) {
    mock_state_t *m = (mock_state_t *)ud;
    m->chime_calls++;
    strncpy(m->last_tone, tone, sizeof(m->last_tone) - 1u);
    m->last_tone[sizeof(m->last_tone) - 1u] = '\0';
    return 0;
}

static void hook_estop(void *ud, pawn_pause_source_t src) {
    mock_state_t *m = (mock_state_t *)ud;
    m->estop_calls++;
    m->last_estop_src = src;
}

static void hook_clear_q(void *ud) {
    mock_state_t *m = (mock_state_t *)ud;
    m->clear_queue_calls++;
}

static int mock_send(void *ud, const char *peer_id, const char *buf, size_t len) {
    mock_state_t *m = (mock_state_t *)ud;
    (void)peer_id;
    assert(len < sizeof(m->tx_buf));
    memcpy(m->tx_buf, buf, len);
    m->tx_buf[len] = '\0';
    m->tx_len = len;
    m->tx_calls++;
    return 0;
}

static int mock_recv(void *ud, char *peer_out, size_t peer_cap,
                     char *buf_out, size_t buf_cap, size_t *out_len) {
    mock_state_t *m = (mock_state_t *)ud;
    if (m->rx_len == 0u) {
        *out_len = 0u;
        return 0;
    }
    assert(m->rx_len < buf_cap);
    strncpy(peer_out, m->rx_peer, peer_cap - 1u);
    peer_out[peer_cap - 1u] = '\0';
    memcpy(buf_out, m->rx_buf, m->rx_len);
    buf_out[m->rx_len] = '\0';
    *out_len = m->rx_len;
    m->rx_len = 0u;
    return 1;
}

static uint64_t mock_now(void *ud) {
    return ((mock_state_t *)ud)->now_ms;
}

static void init_fixture(pawn_ctx_t *ctx, mock_state_t *m, pawn_transport_t *tr) {
    pawn_hooks_t hooks = {
        .user_data = m,
        .on_set_mic = hook_set_mic,
        .on_set_audio_upload = hook_set_upload,
        .on_set_camera = hook_set_cam,
        .on_set_mute = hook_set_mute,
        .on_camera_capture = hook_snap,
        .on_play_emote = hook_emote,
        .on_wheel_nudge = hook_wheel,
        .on_chime = hook_chime,
        .on_emergency_stop = hook_estop,
        .on_clear_transient_queue = hook_clear_q
    };
    memset(m, 0, sizeof(*m));
    tr->name = "mock";
    tr->user_data = m;
    tr->send = mock_send;
    tr->recv = mock_recv;
    tr->now_ms = mock_now;
    tr->disconnect = NULL;
    pawn_init(ctx, tr, &hooks);
}

static pawn_err_t send_frame(pawn_ctx_t *ctx, const char *peer, const char *frame,
                             uint64_t now_ms, char *resp, size_t resp_cap) {
    size_t len = 0u;
    return pawn_handle_frame(ctx, peer, frame, strlen(frame), now_ms, resp, resp_cap, &len);
}

static void test_cold_start_defaults(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    char resp[PAWN_FRAME_MAX];

    init_fixture(&ctx, &m, &tr);
    assert(ctx.mic_capture == false);
    assert(ctx.audio_upload == false);
    assert(ctx.camera_enabled == false);
    assert(ctx.paused == false);
    assert(ctx.pause_reason == PAWN_PAUSE_NONE);
    assert(ctx.muted == false);
    assert(ctx.bonded == false);
    assert(ctx.pairing_window_open == false);
    assert(ctx.session_epoch == 0u);

    /* Unbonded peer is rejected */
    assert(send_frame(&ctx, "phone_a", "cmd=status", 100u, resp, sizeof(resp)) == PAWN_ERR_UNAUTHORIZED);
    assert(strstr(resp, "err=E004") != NULL);
}

static void test_privacy_gating(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    char resp[PAWN_FRAME_MAX];

    init_fixture(&ctx, &m, &tr);
    assert(pawn_on_button_hold(&ctx, 5000u, 1000u) == true);
    assert(pawn_bond_peer(&ctx, "owner1", 1500u) == PAWN_OK);

    /* audio_upload cannot turn on without mic_capture */
    assert(send_frame(&ctx, "owner1", "cmd=set_audio_upload val=1", 1600u, resp, sizeof(resp)) == PAWN_ERR_PRIVACY_GATED);
    assert(ctx.audio_upload == false);
    assert(m.upload_calls == 0);

    /* Hardware ACK failure keeps mic_capture=false */
    m.fail_next_mic = true;
    assert(send_frame(&ctx, "owner1", "cmd=set_mic val=1", 1610u, resp, sizeof(resp)) == PAWN_ERR_TRANSPORT);
    assert(ctx.mic_capture == false);

    /* Enable mic, then enable upload */
    assert(send_frame(&ctx, "owner1", "cmd=set_mic val=1", 1620u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.mic_capture == true);
    assert(send_frame(&ctx, "owner1", "cmd=set_audio_upload val=1", 1630u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.audio_upload == true);

    /* Turning mic off atomically forces audio_upload=false */
    assert(send_frame(&ctx, "owner1", "cmd=set_mic val=0", 1640u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.mic_capture == false);
    assert(ctx.audio_upload == false);
    assert(m.last_upload == false);
    assert(m.last_mic == false);

    /* Camera capture rejected with E009 when disabled */
    assert(send_frame(&ctx, "owner1", "cmd=camera_capture", 1650u, resp, sizeof(resp)) == PAWN_ERR_CAMERA_DISABLED);
    assert(strstr(resp, "err=E009") != NULL);
    assert(m.snap_calls == 0);

    /* Camera hardware failure keeps camera_enabled=false */
    m.fail_next_cam = true;
    assert(send_frame(&ctx, "owner1", "cmd=set_camera val=1", 1660u, resp, sizeof(resp)) == PAWN_ERR_TRANSPORT);
    assert(ctx.camera_enabled == false);

    /* Enable camera -> capture works -> disable camera -> rejected again */
    assert(send_frame(&ctx, "owner1", "cmd=set_camera val=1", 1670u, resp, sizeof(resp)) == PAWN_OK);
    assert(send_frame(&ctx, "owner1", "cmd=camera_capture", 1680u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.snap_calls == 1);
    assert(send_frame(&ctx, "owner1", "cmd=set_camera val=0", 1690u, resp, sizeof(resp)) == PAWN_OK);
    assert(send_frame(&ctx, "owner1", "cmd=camera_capture", 1700u, resp, sizeof(resp)) == PAWN_ERR_CAMERA_DISABLED);
    assert(m.snap_calls == 1);
}

static void test_epoch_ttl_and_replay(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    char resp[PAWN_FRAME_MAX];
    uint64_t e1, e2;

    init_fixture(&ctx, &m, &tr);
    assert(pawn_on_button_hold(&ctx, 5000u, 100u) == true);
    assert(pawn_bond_peer(&ctx, "owner1", 200u) == PAWN_OK);

    e1 = pawn_on_connect(&ctx);
    assert(e1 == 1u);

    /* Fresh valid emote executes */
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=1 seq=1 ttl_ms=500 sent_ms=1000 emote=wave",
                      1200u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.emote_calls == 1);
    assert(strcmp(m.last_emote, "wave") == 0);

    /* Duplicate seq rejected with E003 */
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=1 seq=1 ttl_ms=500 sent_ms=1200 emote=nod",
                      1250u, resp, sizeof(resp)) == PAWN_ERR_EXPIRED_OR_REPLAY);
    assert(strstr(resp, "err=E003") != NULL);
    assert(m.emote_calls == 1);

    /* Expired TTL rejected with E003 */
    assert(send_frame(&ctx, "owner1",
                      "cmd=wheel_nudge epoch=1 seq=2 ttl_ms=300 sent_ms=1000 left=20 right=20 dur_ms=200",
                      1300u, resp, sizeof(resp)) == PAWN_ERR_EXPIRED_OR_REPLAY);
    assert(strstr(resp, "err=E003") != NULL);
    assert(m.wheel_calls == 0);

    /* ttl_ms=0 rejected with E003 */
    assert(send_frame(&ctx, "owner1",
                      "cmd=chime epoch=1 seq=2 ttl_ms=0 tone=ping",
                      1300u, resp, sizeof(resp)) == PAWN_ERR_EXPIRED_OR_REPLAY);
    assert(m.chime_calls == 0);

    /* Future sent_ms (clock skew / underflow guard) rejected with E003 */
    assert(send_frame(&ctx, "owner1",
                      "cmd=chime epoch=1 seq=2 ttl_ms=500 sent_ms=2000 tone=ping",
                      1300u, resp, sizeof(resp)) == PAWN_ERR_EXPIRED_OR_REPLAY);

    /* Valid wheel nudge and chime execute; mute suppresses chime hook */
    assert(send_frame(&ctx, "owner1",
                      "cmd=wheel_nudge epoch=1 seq=2 ttl_ms=500 sent_ms=1300 left=-30 right=30 dur_ms=250",
                      1350u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.wheel_calls == 1);
    assert(m.last_left == -30 && m.last_right == 30 && m.last_dur == 250u);

    assert(send_frame(&ctx, "owner1", "cmd=set_mute val=1", 1360u, resp, sizeof(resp)) == PAWN_OK);
    assert(send_frame(&ctx, "owner1",
                      "cmd=chime epoch=1 seq=3 ttl_ms=500 sent_ms=1360 tone=ready",
                      1400u, resp, sizeof(resp)) == PAWN_OK);
    assert(strstr(resp, "suppressed=1") != NULL);
    assert(m.chime_calls == 0);
    assert(ctx.suppressed_chime_count == 1u);

    assert(send_frame(&ctx, "owner1", "cmd=set_mute val=0", 1410u, resp, sizeof(resp)) == PAWN_OK);
    assert(send_frame(&ctx, "owner1",
                      "cmd=chime epoch=1 seq=4 ttl_ms=500 sent_ms=1410 tone=ready",
                      1450u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.chime_calls == 1);

    /* Reconnect increments session_epoch and rejects old epoch frames */
    pawn_on_disconnect(&ctx);
    e2 = pawn_on_connect(&ctx);
    assert(e2 == e1 + 1u);
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=1 seq=10 ttl_ms=1000 sent_ms=1500 emote=stale",
                      1550u, resp, sizeof(resp)) == PAWN_ERR_EXPIRED_OR_REPLAY);
    assert(strstr(resp, "err=E003") != NULL);
    assert(m.emote_calls == 1);

    /* New epoch frame succeeds starting from seq=1 */
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=2 seq=1 ttl_ms=1000 sent_ms=1500 emote=hello",
                      1550u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.emote_calls == 2);
}

static void test_safety_pause_authority(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    char resp[PAWN_FRAME_MAX];

    init_fixture(&ctx, &m, &tr);
    assert(pawn_on_button_hold(&ctx, 5000u, 100u) == true);
    assert(pawn_bond_peer(&ctx, "owner1", 200u) == PAWN_OK);
    assert(pawn_on_connect(&ctx) == 1u);

    /* APP pause rejects emote/wheel/chime with E002, resumes without confirm */
    assert(send_frame(&ctx, "owner1", "cmd=pause", 300u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.paused == true && ctx.pause_reason == PAWN_PAUSE_APP);
    assert(m.estop_calls == 1);
    assert(send_frame(&ctx, "owner1",
                      "cmd=wheel_nudge epoch=1 seq=1 ttl_ms=500 sent_ms=300 left=10 right=10 dur_ms=100",
                      320u, resp, sizeof(resp)) == PAWN_ERR_PAUSED);
    assert(strstr(resp, "err=E002") != NULL);
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=1 seq=1 ttl_ms=500 sent_ms=300 emote=wave",
                      320u, resp, sizeof(resp)) == PAWN_ERR_PAUSED);
    assert(send_frame(&ctx, "owner1",
                      "cmd=chime epoch=1 seq=1 ttl_ms=500 sent_ms=300 tone=beep",
                      320u, resp, sizeof(resp)) == PAWN_ERR_PAUSED);
    assert(send_frame(&ctx, "owner1", "cmd=resume", 350u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.paused == false);

    /* HW_BTN pause cannot be downgraded by APP pause and requires confirm=1 */
    pawn_trigger_pause(&ctx, PAWN_PAUSE_HW_BTN);
    assert(send_frame(&ctx, "owner1", "cmd=pause", 400u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.pause_reason == PAWN_PAUSE_HW_BTN);
    assert(send_frame(&ctx, "owner1", "cmd=resume", 410u, resp, sizeof(resp)) == PAWN_ERR_CONFIRM_REQUIRED);
    assert(strstr(resp, "err=E005") != NULL);
    assert(ctx.paused == true);
    assert(send_frame(&ctx, "owner1", "cmd=resume confirm=1", 420u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.paused == false);

    /* IMU_PICKUP pause requires confirm=1 */
    pawn_trigger_pause(&ctx, PAWN_PAUSE_IMU_PICKUP);
    assert(send_frame(&ctx, "owner1", "cmd=resume confirm=0", 430u, resp, sizeof(resp)) == PAWN_ERR_CONFIRM_REQUIRED);
    assert(ctx.paused == true);
    assert(send_frame(&ctx, "owner1", "cmd=resume confirm=1", 440u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.paused == false);
    /* Previously blocked seq=1 was not consumed */
    assert(send_frame(&ctx, "owner1",
                      "cmd=play_emote epoch=1 seq=1 ttl_ms=500 sent_ms=440 emote=back",
                      450u, resp, sizeof(resp)) == PAWN_OK);
    assert(m.emote_calls == 1);
}

static void test_single_owner_bonding_lock(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    char resp[PAWN_FRAME_MAX];

    init_fixture(&ctx, &m, &tr);

    /* Short hold (<5s) does not open pairing window */
    assert(pawn_on_button_hold(&ctx, 4999u, 1000u) == false);
    assert(send_frame(&ctx, "phone_a", "cmd=pair_bond", 1000u, resp, sizeof(resp)) == PAWN_ERR_PAIRING_CLOSED);

    /* 5s hold opens window for 60s, times out cleanly at +60000ms */
    assert(pawn_on_button_hold(&ctx, 5000u, 1000u) == true);
    assert(send_frame(&ctx, "phone_a", "cmd=pair_bond", 61000u, resp, sizeof(resp)) == PAWN_ERR_PAIRING_CLOSED);
    assert(ctx.bonded == false);

    /* Bond phone_a within window */
    assert(pawn_on_button_hold(&ctx, 5000u, 2000u) == true);
    assert(send_frame(&ctx, "phone_a", "cmd=pair_bond", 61999u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.bonded == true && strcmp(ctx.bonded_peer, "phone_a") == 0);
    assert(ctx.pairing_window_open == false);
    assert(pawn_on_connect(&ctx) == 1u);

    /* Unauthorized peer & payload spoofing rejected */
    assert(send_frame(&ctx, "phone_b", "cmd=status", 62000u, resp, sizeof(resp)) == PAWN_ERR_UNAUTHORIZED);
    assert(send_frame(&ctx, "phone_b", "cmd=status peer=phone_a", 62001u, resp, sizeof(resp)) == PAWN_ERR_UNAUTHORIZED);

    /* Re-bonding rejected when pairing window is closed */
    assert(send_frame(&ctx, "phone_b", "cmd=pair_bond", 62002u, resp, sizeof(resp)) == PAWN_ERR_PAIRING_CLOSED);
    assert(strcmp(ctx.bonded_peer, "phone_a") == 0);

    /* Re-bonding succeeds when 5s hold opens window; bumps epoch and rejects old owner */
    assert(pawn_on_button_hold(&ctx, 6000u, 70000u) == true);
    assert(send_frame(&ctx, "phone_b", "cmd=pair_bond", 70100u, resp, sizeof(resp)) == PAWN_OK);
    assert(strcmp(ctx.bonded_peer, "phone_b") == 0);
    assert(ctx.session_epoch == 2u);
    assert(send_frame(&ctx, "phone_a", "cmd=status", 70200u, resp, sizeof(resp)) == PAWN_ERR_UNAUTHORIZED);
    assert(send_frame(&ctx, "phone_b", "cmd=status", 70201u, resp, sizeof(resp)) == PAWN_OK);
}

static void test_context_switch_and_queue_and_transport(void) {
    pawn_ctx_t ctx;
    mock_state_t m;
    pawn_transport_t tr;
    pawn_cmd_t cmd;
    bool executed = false;
    char resp[PAWN_FRAME_MAX];

    init_fixture(&ctx, &m, &tr);
    assert(pawn_on_button_hold(&ctx, 5000u, 0u) == true);
    assert(pawn_bond_peer(&ctx, "hub1", 10u) == PAWN_OK);
    assert(pawn_on_connect(&ctx) == 1u);

    /* Enqueue transient command without sent_ms, expire via enqueued_ms */
    assert(pawn_parse_frame("cmd=play_emote epoch=1 seq=5 ttl_ms=200 emote=spin",
                            strlen("cmd=play_emote epoch=1 seq=5 ttl_ms=200 emote=spin"),
                            &cmd) == PAWN_OK);
    assert(pawn_enqueue_transient(&ctx, &cmd, 1000u) == PAWN_OK);
    assert(ctx.queue_count == 1u);
    assert(pawn_pop_and_exec_transient(&ctx, 1200u, &executed) == PAWN_ERR_EXPIRED_OR_REPLAY);
    assert(executed == false);
    assert(m.emote_calls == 0);

    /* Context switch clears queued transient commands and invokes hook */
    assert(pawn_enqueue_transient(&ctx, &cmd, 2000u) == PAWN_OK);
    assert(ctx.queue_count == 1u);
    int clears_before = m.clear_queue_calls;
    assert(send_frame(&ctx, "hub1", "cmd=switch_context campaign=camp1 char=bard",
                      2010u, resp, sizeof(resp)) == PAWN_OK);
    assert(ctx.queue_count == 0u);
    assert(ctx.context_gen == 1u);
    assert(ctx.has_last_seq == false);
    assert(strcmp(ctx.campaign_id, "camp1") == 0);
    assert(strcmp(ctx.character_id, "bard") == 0);
    assert(m.clear_queue_calls == clears_before + 1);

    /* Transport poll end-to-end */
    m.now_ms = 3000u;
    strcpy(m.rx_peer, "hub1");
    strcpy(m.rx_buf, "cmd=status");
    m.rx_len = strlen(m.rx_buf);
    assert(pawn_poll_transport(&ctx) == PAWN_OK);
    assert(m.tx_calls == 1);
    assert(strstr(m.tx_buf, "ok=1 epoch=1 ctx_gen=1 bonded=1") != NULL);

    /* Malformed frames and wheel bounds rejected with E001 */
    assert(send_frame(&ctx, "hub1", "bad_token", 3010u, resp, sizeof(resp)) == PAWN_ERR_INVALID_CMD);
    assert(strstr(resp, "err=E001") != NULL);
    assert(send_frame(&ctx, "hub1",
                      "cmd=wheel_nudge epoch=1 seq=1 ttl_ms=500 left=150 right=0 dur_ms=100",
                      3011u, resp, sizeof(resp)) == PAWN_ERR_INVALID_CMD);
}

int main(void) {
    test_cold_start_defaults();
    test_privacy_gating();
    test_epoch_ttl_and_replay();
    test_safety_pause_authority();
    test_single_owner_bonding_lock();
    test_context_switch_and_queue_and_transport();
    puts("ALL pawn-proto unit tests passed (6/6 suites).");
    return 0;
}
