/*
 * Minimal udev v4l_id helper for RV1106 Buildroot uClibc (libc-only, ~6 KB).
 * Emits ID_V4L_VERSION, ID_V4L_PRODUCT, and ID_V4L_CAPABILITIES for
 * /lib/udev/rules.d/60-persistent-v4l.rules.
 */
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int fd;
    struct v4l2_capability v2cap;

    if (argc < 2 || argv[1][0] == '\0')
        return 2;

    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        printf("Usage: %s <device>\n", argv[0]);
        return 0;
    }

    fd = open(argv[1], O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return 3;

    memset(&v2cap, 0, sizeof(v2cap));
    if (ioctl(fd, VIDIOC_QUERYCAP, &v2cap) == 0) {
        unsigned int caps = v2cap.capabilities;
        if (caps & V4L2_CAP_DEVICE_CAPS)
            caps = v2cap.device_caps;

        printf("ID_V4L_VERSION=2\n");
        printf("ID_V4L_PRODUCT=%s\n", (const char *)v2cap.card);
        printf("ID_V4L_CAPABILITIES=:");
        if (caps & (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_VIDEO_CAPTURE_MPLANE))
            printf("capture:");
        if (caps & (V4L2_CAP_VIDEO_OUTPUT | V4L2_CAP_VIDEO_OUTPUT_MPLANE))
            printf("video_output:");
        if (caps & V4L2_CAP_VIDEO_OVERLAY)
            printf("video_overlay:");
        if (caps & V4L2_CAP_AUDIO)
            printf("audio:");
        if (caps & V4L2_CAP_TUNER)
            printf("tuner:");
        if (caps & V4L2_CAP_RADIO)
            printf("radio:");
        printf("\n");
    }

    close(fd);
    return 0;
}
