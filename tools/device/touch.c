/* Taps or drags on the MPC's touchscreen, for testing: touch X Y [X2 Y2 MS], in upright screen pixels (1280 x 800).
 * Written for the Live III (portrait panel, ILI210x). */
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int fd;
static void ev(int t, int c, int v) {
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = t, e.code = c, e.value = v;
    (void)!write(fd, &e, sizeof e);
}
static void at(double x, double y, int mx, int my) {
    int px = (int)(y * mx / 800), py = (int)((1279 - x) * my / 1280);
    ev(EV_ABS, ABS_MT_POSITION_X, px), ev(EV_ABS, ABS_MT_POSITION_Y, py), ev(EV_ABS, ABS_X, px), ev(EV_ABS, ABS_Y, py);
}
int main(int c, char **v) {
    struct input_absinfo ax, ay;
    if (c < 3 || (fd = open("/dev/input/event2", O_RDWR)) < 0) return 1;
    ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax), ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay);
    int mx = ax.maximum + 1, my = ay.maximum + 1;
    double x = atof(v[1]), y = atof(v[2]), x2 = c > 4 ? atof(v[3]) : x, y2 = c > 4 ? atof(v[4]) : y;
    int ms = c > 5 ? atoi(v[5]) : 80, n = ms / 16;
    ev(EV_ABS, ABS_MT_SLOT, 0), ev(EV_ABS, ABS_MT_TRACKING_ID, 4242), at(x, y, mx, my), ev(EV_KEY, BTN_TOUCH, 1), ev(EV_SYN, SYN_REPORT, 0);
    for (int i = 1; i <= n; i++) {
        usleep(16000);
        if (c > 4) at(x + (x2 - x) * i / n, y + (y2 - y) * i / n, mx, my), ev(EV_SYN, SYN_REPORT, 0);
    }
    ev(EV_ABS, ABS_MT_TRACKING_ID, -1), ev(EV_KEY, BTN_TOUCH, 0), ev(EV_SYN, SYN_REPORT, 0);
    printf("%d x %d\n", mx, my);
    return 0;
}
