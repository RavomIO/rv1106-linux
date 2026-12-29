/*
 * Zero-dependency ALSA control & capture helper for RV1106 internal ACODEC.
 * Uses Linux <sound/asound.h> ioctls directly on /dev/snd/controlC0 and
 * /dev/snd/pcmC0D0c so dual-differential MIC initialization works without amixer.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>

#define CTL_DEV "/dev/snd/controlC0"
#define PCM_CAP_DEV "/dev/snd/pcmC0D0c"

static int find_ctl_by_name(int fd, const char *name, struct snd_ctl_elem_info *out_info)
{
    struct snd_ctl_elem_list list;
    memset(&list, 0, sizeof(list));
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0)
        return -1;
    if (list.count == 0)
        return -1;

    struct snd_ctl_elem_id *pids = calloc(list.count, sizeof(*pids));
    if (!pids)
        return -1;

    list.space = list.count;
    list.pids = pids;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
        free(pids);
        return -1;
    }

    int found = -1;
    for (unsigned int i = 0; i < list.used; i++) {
        if (strcmp((const char *)pids[i].name, name) == 0) {
            memset(out_info, 0, sizeof(*out_info));
            out_info->id = pids[i];
            if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, out_info) == 0)
                found = 0;
            break;
        }
    }
    free(pids);
    return found;
}

static int list_controls(int fd)
{
    struct snd_ctl_elem_list list;
    memset(&list, 0, sizeof(list));
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
        perror("SNDRV_CTL_IOCTL_ELEM_LIST");
        return 1;
    }
    struct snd_ctl_elem_id *pids = calloc(list.count ? list.count : 1, sizeof(*pids));
    if (!pids)
        return 1;
    list.space = list.count;
    list.pids = pids;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) {
        perror("SNDRV_CTL_IOCTL_ELEM_LIST(2)");
        free(pids);
        return 1;
    }

    for (unsigned int i = 0; i < list.used; i++) {
        struct snd_ctl_elem_info info;
        struct snd_ctl_elem_value val;
        memset(&info, 0, sizeof(info));
        memset(&val, 0, sizeof(val));
        info.id = pids[i];
        val.id = pids[i];
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
            continue;
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &val) < 0)
            continue;

        if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
            printf("[%2u] %-30s INT  val=%ld (min=%ld max=%ld)\n",
                   pids[i].numid, pids[i].name,
                   val.value.integer.value[0],
                   info.value.integer.min, info.value.integer.max);
        } else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
            unsigned int cur = val.value.enumerated.item[0];
            info.value.enumerated.item = cur;
            ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info);
            printf("[%2u] %-30s ENUM val=%u ('%s', items=%u)\n",
                   pids[i].numid, pids[i].name, cur,
                   info.value.enumerated.name, info.value.enumerated.items);
        } else if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN) {
            printf("[%2u] %-30s BOOL val=%ld\n",
                   pids[i].numid, pids[i].name, val.value.integer.value[0]);
        }
    }
    free(pids);
    return 0;
}

static int set_int_ctl(int fd, const char *name, long target)
{
    struct snd_ctl_elem_info info;
    if (find_ctl_by_name(fd, name, &info) < 0) {
        fprintf(stderr, "acodec-init: control '%s' not found\n", name);
        return -1;
    }
    struct snd_ctl_elem_value val;
    memset(&val, 0, sizeof(val));
    val.id = info.id;
    for (unsigned int i = 0; i < info.count && i < 128; i++)
        val.value.integer.value[i] = target;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0) {
        fprintf(stderr, "acodec-init: write '%s'=%ld failed: %s\n",
                name, target, strerror(errno));
        return -1;
    }
    return 0;
}

static int set_enum_ctl(int fd, const char *name, const char *item_name)
{
    struct snd_ctl_elem_info info;
    if (find_ctl_by_name(fd, name, &info) < 0) {
        fprintf(stderr, "acodec-init: control '%s' not found\n", name);
        return -1;
    }
    if (info.type != SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
        fprintf(stderr, "acodec-init: control '%s' is not enumerated\n", name);
        return -1;
    }
    unsigned int total = info.value.enumerated.items;
    int match = -1;
    for (unsigned int i = 0; i < total; i++) {
        info.value.enumerated.item = i;
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) == 0 &&
            strcmp(info.value.enumerated.name, item_name) == 0) {
            match = (int)i;
            break;
        }
    }
    if (match < 0) {
        fprintf(stderr, "acodec-init: enum '%s' item '%s' not found\n", name, item_name);
        return -1;
    }
    struct snd_ctl_elem_value val;
    memset(&val, 0, sizeof(val));
    val.id = info.id;
    for (unsigned int i = 0; i < info.count && i < 128; i++)
        val.value.enumerated.item[i] = (unsigned int)match;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0) {
        fprintf(stderr, "acodec-init: write '%s'='%s' failed: %s\n",
                name, item_name, strerror(errno));
        return -1;
    }
    return 0;
}

static int init_dual_mic(int fd)
{
    int rc = 0;
    rc |= set_int_ctl(fd, "ADC ALC Left Volume", 26);
    rc |= set_int_ctl(fd, "ADC ALC Right Volume", 26);
    rc |= set_int_ctl(fd, "ADC MIC Left Gain", 3);
    rc |= set_int_ctl(fd, "ADC MIC Right Gain", 3);
    rc |= set_enum_ctl(fd, "ADC MICBIAS Voltage", "VREFx0_975");
    rc |= set_enum_ctl(fd, "ADC Mode", "DiffadcLR");
    if (rc == 0)
        printf("acodec-init: dual differential MIC initialized OK\n");
    return rc ? 1 : 0;
}

int main(int argc, char **argv)
{
    const char *mode = (argc >= 2) ? argv[1] : "--init";
    int fd = open(CTL_DEV, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "acodec-init: open %s failed: %s\n", CTL_DEV, strerror(errno));
        return 1;
    }
    int ret = 0;
    if (strcmp(mode, "--list") == 0) {
        ret = list_controls(fd);
    } else if (strcmp(mode, "--init") == 0) {
        ret = init_dual_mic(fd);
    } else {
        fprintf(stderr, "Usage: %s [--init|--list]\n", argv[0]);
        ret = 2;
    }
    close(fd);
    return ret;
}
