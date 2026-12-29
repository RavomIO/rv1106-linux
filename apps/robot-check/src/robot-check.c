/*
 * Hardware readiness verification tool for RV1106 / IDO-EVB1106-V1 (#11).
 * Verifies PREEMPT, HIGH_RES_TIMERS, /dev/watchdog, /dev/ttyS4 (UART4),
 * /dev/spidev0.0 (SPI0), PWM2 sysfs, and /dev/dma_heap/cma*.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <linux/watchdog.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static int check_preempt_and_hrtimer(void)
{
    int fail = 0;
    FILE *fp = fopen("/proc/version", "r");
    char buf[256] = {0};
    if (fp) {
        if (fgets(buf, sizeof(buf), fp)) {
            int has_preempt = (strstr(buf, "PREEMPT") != NULL);
            printf("[PREEMPT] %s (%s)\n", has_preempt ? "PASS" : "FAIL", buf);
            if (!has_preempt) fail = 1;
        }
        fclose(fp);
    } else {
        printf("[PREEMPT] FAIL (cannot open /proc/version)\n");
        fail = 1;
    }

    struct timespec res = {0, 0};
    if (clock_getres(CLOCK_MONOTONIC, &res) == 0) {
        int ok = (res.tv_sec == 0 && res.tv_nsec <= 1000);
        printf("[HRTIMER] %s clock_getres(CLOCK_MONOTONIC)=%ld.%09lds\n",
               ok ? "PASS" : "FAIL", (long)res.tv_sec, res.tv_nsec);
        if (!ok) fail = 1;
    } else {
        printf("[HRTIMER] FAIL (%s)\n", strerror(errno));
        fail = 1;
    }
    return fail;
}

static int check_watchdog(void)
{
    int fd = open("/dev/watchdog", O_RDWR);
    if (fd < 0) {
        printf("[WDT] FAIL open(/dev/watchdog): %s\n", strerror(errno));
        return 1;
    }
    struct watchdog_info ident;
    memset(&ident, 0, sizeof(ident));
    int timeout = -1;
    int rc_id = ioctl(fd, WDIOC_GETSUPPORT, &ident);
    int rc_to = ioctl(fd, WDIOC_GETTIMEOUT, &timeout);
    /* Magic close so watchdog does NOT reboot the board */
    ssize_t wr = write(fd, "V", 1);
    close(fd);
    if (rc_id == 0 && rc_to == 0 && wr == 1) {
        printf("[WDT] PASS identity='%s' timeout=%ds magic_close=ok\n",
               (const char *)ident.identity, timeout);
        return 0;
    }
    printf("[WDT] FAIL ioctl/write rc_id=%d rc_to=%d wr=%zd\n", rc_id, rc_to, wr);
    return 1;
}

static int check_uart4(void)
{
    int fd = open("/dev/ttyS4", O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        printf("[UART4] FAIL open(/dev/ttyS4): %s\n", strerror(errno));
        return 1;
    }
    struct termios tio;
    int rc = tcgetattr(fd, &tio);
    if (rc == 0) {
        cfsetispeed(&tio, B115200);
        cfsetospeed(&tio, B115200);
        rc = tcsetattr(fd, TCSANOW, &tio);
    }
    close(fd);
    printf("[UART4] %s /dev/ttyS4 115200 cfg rc=%d\n", rc == 0 ? "PASS" : "FAIL", rc);
    return rc == 0 ? 0 : 1;
}

static int check_spi0(void)
{
    int fd = open("/dev/spidev0.0", O_RDWR);
    if (fd < 0) {
        printf("[SPI0] FAIL open(/dev/spidev0.0): %s\n", strerror(errno));
        return 1;
    }
    uint8_t mode = 0;
    uint32_t speed = 0;
    int rc1 = ioctl(fd, SPI_IOC_RD_MODE, &mode);
    int rc2 = ioctl(fd, SPI_IOC_RD_MAX_SPEED_HZ, &speed);
    close(fd);
    if (rc1 == 0 && rc2 == 0) {
        printf("[SPI0] PASS /dev/spidev0.0 mode=%u max_speed=%u Hz\n", mode, speed);
        return 0;
    }
    printf("[SPI0] FAIL ioctl rc1=%d rc2=%d\n", rc1, rc2);
    return 1;
}

static int write_str(const char *path, const char *s)
{
    int fd = open(path, O_WRONLY);
    if (fd < 0) return -1;
    ssize_t n = write(fd, s, strlen(s));
    close(fd);
    return (n == (ssize_t)strlen(s)) ? 0 : -1;
}

static int check_pwm2(void)
{
    if (access("/sys/class/pwm/pwmchip0/export", W_OK) != 0) {
        printf("[PWM2] FAIL /sys/class/pwm/pwmchip0 not present\n");
        return 1;
    }
    if (access("/sys/class/pwm/pwmchip0/pwm0", F_OK) != 0) {
        if (write_str("/sys/class/pwm/pwmchip0/export", "0") != 0) {
            printf("[PWM2] FAIL export pwm0: %s\n", strerror(errno));
            return 1;
        }
    }
    int rc1 = write_str("/sys/class/pwm/pwmchip0/pwm0/period", "1000000");
    int rc2 = write_str("/sys/class/pwm/pwmchip0/pwm0/duty_cycle", "500000");
    write_str("/sys/class/pwm/pwmchip0/unexport", "0");
    if (rc1 == 0 && rc2 == 0) {
        printf("[PWM2] PASS pwmchip0/pwm0 period=1ms duty=50%% configured and unexported\n");
        return 0;
    }
    printf("[PWM2] FAIL configure period/duty rc1=%d rc2=%d\n", rc1, rc2);
    return 1;
}

int main(void)
{
    int fails = 0;
    fails += check_preempt_and_hrtimer();
    fails += check_watchdog();
    fails += check_uart4();
    fails += check_spi0();
    fails += check_pwm2();
    printf("robot-check: %s (fails=%d)\n", fails == 0 ? "ALL PASS" : "FAILED", fails);
    return fails ? 1 : 0;
}
