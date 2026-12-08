/*
 * input_uinput.c — Linux yadrosining virtual kiritish qurilmasi (/dev/uinput).
 *
 * ioctl() bilan "virtual klaviatura+sichqoncha" yaratamiz, so'ng write() bilan input_event
 * yuboramiz. Yadro darajasida ishlaydi, shuning uchun Wayland'ning har qanday muhitida bo'ladi.
 * /dev/uinput ga yozish huquqi kerak (standart holatda faqat root). README'dagi udev qoidasiga qarang.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "input.h"

typedef struct {
    int fd;
    double rx, ry;    /* kasr qoldiqlari (uinput faqat butun son qabul qiladi) */
} uinput_t;

void *uinput_new(void)
{
    uinput_t *u = calloc(1, sizeof *u);
    if (u)
        u->fd = -1;
    return u;
}

static int emit(uinput_t *u, int type, int code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = (unsigned short)type;
    ev.code = (unsigned short)code;
    ev.value = value;
    return write(u->fd, &ev, sizeof ev) == (ssize_t)sizeof ev ? 0 : -1;
}

static int syn(uinput_t *u)
{
    return emit(u, EV_SYN, SYN_REPORT, 0);
}

static int uinput_start(void *impl, char *err, size_t errsz)
{
    uinput_t *u = impl;
    if (access("/dev/uinput", F_OK) != 0) {
        snprintf(err, errsz, "/dev/uinput yo'q (sudo modprobe uinput)");
        return -1;
    }
    u->fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (u->fd < 0) {
        snprintf(err, errsz, "/dev/uinput ga yozish huquqi yo'q (README: udev qoidasi): %s", strerror(errno));
        return -1;
    }
    /* qurilma imkoniyatlari: tugmalar va nisbiy o'qlar */
    ioctl(u->fd, UI_SET_EVBIT, EV_KEY);
    static const char *names[] = { "Alt", "Shift", "Ctrl", "Super", "Tab", "Escape", "Left", "Right", "Up",
                                   "Down", "Page_Up", "Page_Down", "equal", "minus", "AudioPlay", "AudioMute",
                                   "AudioLowerVolume", "AudioRaiseVolume" };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        ioctl(u->fd, UI_SET_KEYBIT, key_find(names[i])->evdev);
    ioctl(u->fd, UI_SET_KEYBIT, BTN_LEFT);
    ioctl(u->fd, UI_SET_KEYBIT, BTN_RIGHT);
    ioctl(u->fd, UI_SET_KEYBIT, BTN_MIDDLE);
    ioctl(u->fd, UI_SET_EVBIT, EV_REL);
    ioctl(u->fd, UI_SET_RELBIT, REL_X);
    ioctl(u->fd, UI_SET_RELBIT, REL_Y);
    ioctl(u->fd, UI_SET_RELBIT, REL_WHEEL);

    struct uinput_setup us;
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    us.id.vendor = 0x4A52;    /* "JR" */
    us.id.product = 0x0001;
    snprintf(us.name, UINPUT_MAX_NAME_SIZE, "jarvis-virtual-input");
    if (ioctl(u->fd, UI_DEV_SETUP, &us) < 0 || ioctl(u->fd, UI_DEV_CREATE) < 0) {
        snprintf(err, errsz, "uinput qurilmasini yaratib bo'lmadi: %s", strerror(errno));
        close(u->fd);
        u->fd = -1;
        return -1;
    }
    usleep(100000);   /* tizim yangi qurilmani tanib olishi uchun */
    return 0;
}

static int uinput_key(void *impl, const key_def_t *k, bool down)
{
    uinput_t *u = impl;
    return emit(u, EV_KEY, k->evdev, down ? 1 : 0) || syn(u);
}

static int uinput_button(void *impl, int code, bool down)
{
    uinput_t *u = impl;
    return emit(u, EV_KEY, code, down ? 1 : 0) || syn(u);
}

static int uinput_motion(void *impl, double dx, double dy)
{
    uinput_t *u = impl;
    u->rx += dx;
    u->ry += dy;
    int ix = (int)u->rx, iy = (int)u->ry;
    u->rx -= ix;
    u->ry -= iy;
    int rc = 0;
    if (ix)
        rc |= emit(u, EV_REL, REL_X, ix);
    if (iy)
        rc |= emit(u, EV_REL, REL_Y, iy);
    if (ix || iy)
        rc |= syn(u);
    return rc;
}

static int uinput_scroll(void *impl, int steps)
{
    uinput_t *u = impl;
    /* evdev'da REL_WHEEL > 0 = yuqoriga; bizda steps > 0 = pastga */
    return emit(u, EV_REL, REL_WHEEL, -steps) || syn(u);
}

static void uinput_close(void *impl)
{
    uinput_t *u = impl;
    if (!u)
        return;
    if (u->fd >= 0) {
        ioctl(u->fd, UI_DEV_DESTROY);
        close(u->fd);
    }
    free(u);
}

const input_ops_t UINPUT_OPS = {
    .name = "uinput",
    .start = uinput_start,
    .key = uinput_key,
    .button = uinput_button,
    .motion = uinput_motion,
    .scroll = uinput_scroll,
    .close = uinput_close,
};
