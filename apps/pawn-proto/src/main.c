#define _POSIX_C_SOURCE 200809L

#include "pawn_proto.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static uint64_t monotonic_now_ms(void *user_data) {
    struct timespec ts;
    (void)user_data;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0u;
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static int stdio_send(void *user_data, const char *peer_id, const char *buf, size_t len) {
    (void)user_data;
    (void)peer_id;
    if (fwrite(buf, 1u, len, stdout) != len || fputc('\n', stdout) == EOF) {
        return -1;
    }
    return fflush(stdout) == 0 ? 0 : -1;
}

static int stdio_recv(void *user_data, char *peer_out, size_t peer_cap,
                      char *buf_out, size_t buf_cap, size_t *out_len) {
    char line[PAWN_FRAME_MAX];
    size_t len;
    (void)user_data;
    if (peer_out != NULL && peer_cap > 0u) {
        peer_out[0] = '\0';
    }
    if (fgets(line, (int)sizeof(line), stdin) == NULL) {
        return -1;
    }
    len = strlen(line);
    while (len > 0u && (line[len - 1u] == '\n' || line[len - 1u] == '\r')) {
        len--;
    }
    if (len >= buf_cap) {
        return -1;
    }
    memcpy(buf_out, line, len);
    buf_out[len] = '\0';
    *out_len = len;
    return len > 0u ? 1 : 0;
}

int main(int argc, char **argv) {
    pawn_transport_t stdio_transport = {
        .name = "stdio-loopback",
        .user_data = NULL,
        .send = stdio_send,
        .recv = stdio_recv,
        .now_ms = monotonic_now_ms,
        .disconnect = NULL
    };
    pawn_ctx_t ctx;
    char out[PAWN_FRAME_MAX];
    size_t out_len = 0u;

    pawn_init(&ctx, &stdio_transport, NULL);
    (void)pawn_on_connect(&ctx);

    if (argc == 2 && strcmp(argv[1], "--status") == 0) {
        if (pawn_format_status(&ctx, out, sizeof(out), &out_len) != PAWN_OK) {
            return 1;
        }
        puts(out);
        return 0;
    }

    while (!feof(stdin)) {
        if (pawn_poll_transport(&ctx) == PAWN_ERR_TRANSPORT && feof(stdin)) {
            break;
        }
    }
    return 0;
}
