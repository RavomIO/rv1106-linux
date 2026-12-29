/*
 * Minimal zero-dependency SNTPv4 client for RV1106 / Buildroot uClibc.
 * Queries standard NTP servers over UDP/123, validates stratum and timestamp
 * sanity, and never hardcodes a fallback date or clobbers a running clock when
 * offline.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define NTP_PORT "123"
#define NTP_EPOCH_OFFSET 2208988800ULL
#define MIN_VALID_UNIX_SEC 1735689600ULL /* 2025-01-01 00:00:00 UTC */
#define MAX_VALID_UNIX_SEC 4102444800ULL /* 2100-01-01 00:00:00 UTC */

static const char *const DEFAULT_SERVERS[] = {
    "ntp.aliyun.com",
    "ntp.tencent.com",
    "time.cloudflare.com",
    "pool.ntp.org",
};

static uint32_t read_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int query_ntp_server(const char *host, int timeout_sec,
                            struct timeval *out_tv, int *out_stratum)
{
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *ai;
    int gai_err;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    gai_err = getaddrinfo(host, NTP_PORT, &hints, &res);
    if (gai_err != 0) {
        fprintf(stderr, "sntp-sync: resolve %s failed: %s\n", host,
                gai_strerror(gai_err));
        return -1;
    }

    for (ai = res; ai != NULL; ai = ai->ai_next) {
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0)
            continue;

        struct timeval tv;
        tv.tv_sec = timeout_sec;
        tv.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        uint8_t req[48];
        uint8_t resp[48];
        memset(req, 0, sizeof(req));
        req[0] = 0x23; /* LI=0, VN=4, Mode=3 (client) */

        struct timeval t1;
        gettimeofday(&t1, NULL);

        ssize_t n = sendto(fd, req, sizeof(req), 0, ai->ai_addr, ai->ai_addrlen);
        if (n != (ssize_t)sizeof(req)) {
            close(fd);
            continue;
        }

        n = recvfrom(fd, resp, sizeof(resp), 0, NULL, NULL);
        struct timeval t4;
        gettimeofday(&t4, NULL);
        close(fd);

        if (n < 48)
            continue;

        uint8_t li = (resp[0] >> 6) & 0x03;
        uint8_t mode = resp[0] & 0x07;
        uint8_t stratum = resp[1];
        if (li == 3 || mode != 4 || stratum < 1 || stratum > 15) {
            fprintf(stderr,
                    "sntp-sync: %s invalid header (li=%u mode=%u stratum=%u)\n",
                    host, li, mode, stratum);
            continue;
        }

        uint32_t tx_sec_ntp = read_be32(resp + 40);
        uint32_t tx_frac = read_be32(resp + 44);
        if ((uint64_t)tx_sec_ntp < NTP_EPOCH_OFFSET)
            continue;

        uint64_t unix_sec = (uint64_t)tx_sec_ntp - NTP_EPOCH_OFFSET;
        if (unix_sec < MIN_VALID_UNIX_SEC || unix_sec >= MAX_VALID_UNIX_SEC) {
            fprintf(stderr, "sntp-sync: %s timestamp out of range (%llu)\n",
                    host, (unsigned long long)unix_sec);
            continue;
        }

        /* Add half RTT compensation (clamped to [0, 2s]) */
        int64_t rtt_us = (int64_t)(t4.tv_sec - t1.tv_sec) * 1000000LL +
                         (int64_t)(t4.tv_usec - t1.tv_usec);
        if (rtt_us < 0 || rtt_us > 2000000LL)
            rtt_us = 0;

        uint64_t usec = (((uint64_t)tx_frac * 1000000ULL) >> 32) + (uint64_t)(rtt_us / 2);
        unix_sec += usec / 1000000ULL;
        usec %= 1000000ULL;

        out_tv->tv_sec = (time_t)unix_sec;
        out_tv->tv_usec = (suseconds_t)usec;
        *out_stratum = (int)stratum;
        freeaddrinfo(res);
        return 0;
    }

    freeaddrinfo(res);
    return -1;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s [--apply|--check] [--timeout SEC] [server ...]\n",
            prog);
}

int main(int argc, char **argv)
{
    int apply = 0;
    int timeout_sec = 3;
    const char *servers[16];
    int nservers = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--apply") == 0) {
            apply = 1;
        } else if (strcmp(argv[i], "--check") == 0) {
            apply = 0;
        } else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
            timeout_sec = atoi(argv[++i]);
            if (timeout_sec < 1 || timeout_sec > 30)
                timeout_sec = 3;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            usage(argv[0]);
            return 2;
        } else if (nservers < 16) {
            servers[nservers++] = argv[i];
        }
    }

    if (nservers == 0) {
        nservers = (int)(sizeof(DEFAULT_SERVERS) / sizeof(DEFAULT_SERVERS[0]));
        for (int i = 0; i < nservers; i++)
            servers[i] = DEFAULT_SERVERS[i];
    }

    for (int i = 0; i < nservers; i++) {
        struct timeval ntp_tv;
        int stratum = 0;
        if (query_ntp_server(servers[i], timeout_sec, &ntp_tv, &stratum) != 0)
            continue;

        struct timeval now_tv;
        gettimeofday(&now_tv, NULL);
        double offset = (double)(ntp_tv.tv_sec - now_tv.tv_sec) +
                        (double)(ntp_tv.tv_usec - now_tv.tv_usec) / 1e6;

        struct tm utc_tm;
        char tbuf[32];
        gmtime_r(&ntp_tv.tv_sec, &utc_tm);
        strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S UTC", &utc_tm);

        if (apply) {
            if (settimeofday(&ntp_tv, NULL) != 0) {
                fprintf(stderr, "sntp-sync: settimeofday failed: %s\n",
                        strerror(errno));
                return 1;
            }
            printf("sntp-sync: applied %s from %s (stratum=%d offset=%+.3fs)\n",
                   tbuf, servers[i], stratum, offset);
        } else {
            printf("sntp-sync: check %s from %s (stratum=%d offset=%+.3fs)\n",
                   tbuf, servers[i], stratum, offset);
        }
        return 0;
    }

    fprintf(stderr, "sntp-sync: no reachable trusted NTP server; clock unchanged\n");
    return 1;
}
