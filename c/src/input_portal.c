/*
 * input_portal.c — XDG RemoteDesktop portal orqali kiritish (GNOME Wayland'ning rasmiy yo'li).
 *
 * D-Bus bilan sd-bus (libsystemd) orqali gaplashamiz:
 *   CreateSession -> SelectDevices (klaviatura + sichqoncha) -> Start (GNOME ruxsat dialogi)
 * Har bir so'rov javobi Request.Response signali bilan keladi, shuning uchun signalga
 * oldindan obuna bo'lib, so'ng sd_bus_process/sd_bus_wait bilan kutamiz.
 * Ruxsat tokeni (restore_token) faylga 0600 huquq bilan saqlanadi: keyingi safar dialog chiqmaydi.
 * Python versiyasi (input_backend/portal.py) bilan bir xil token fayli ishlatiladi.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include "common.h"
#include "input.h"

#define DEST "org.freedesktop.portal.Desktop"
#define OBJ "/org/freedesktop/portal/desktop"
#define RD "org.freedesktop.portal.RemoteDesktop"
#define DEVICE_KEYBOARD 1u
#define DEVICE_POINTER 2u
#define DEVICE_TYPES (DEVICE_KEYBOARD | DEVICE_POINTER)

typedef struct {
    sd_bus *bus;
    char session[512];
    char sender[128];
    unsigned n;
    char token_file[512];
    /* oxirgi Response signali natijasi */
    bool got;
    uint32_t code, devices;
    bool has_devices;
    char session_handle[512];
    char restore_token[512];
} portal_t;

void *portal_new(const char *token_file)
{
    portal_t *p = calloc(1, sizeof *p);
    if (!p)
        return NULL;
    if (token_file[0] == '~') {
        const char *home = getenv("HOME");
        snprintf(p->token_file, sizeof p->token_file, "%s%s", home ? home : "", token_file + 1);
    } else {
        snprintf(p->token_file, sizeof p->token_file, "%s", token_file);
    }
    return p;
}

/* ---------------- ruxsat tokeni fayli ---------------- */

static bool load_token(portal_t *p, char *out, size_t outsz)
{
    FILE *f = fopen(p->token_file, "r");
    if (!f)
        return false;
    char buf[2048];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    char *types = strstr(buf, "\"types\"");
    char *tok = strstr(buf, "\"restore_token\"");
    if (!types || !tok)
        return false;
    types = strchr(types, ':');
    if (!types || atoi(types + 1) != (int)DEVICE_TYPES)   /* qurilma turlari o'zgargan: yaroqsiz */
        return false;
    tok = strchr(tok + 15, '"');
    if (!tok)
        return false;
    char *end = strchr(tok + 1, '"');
    if (!end || (size_t)(end - tok - 1) >= outsz)
        return false;
    memcpy(out, tok + 1, (size_t)(end - tok - 1));
    out[end - tok - 1] = '\0';
    return true;
}

static void mkdir_p(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *s = tmp + 1; *s; s++)
        if (*s == '/') {
            *s = '\0';
            mkdir(tmp, 0700);
            *s = '/';
        }
}

static void save_token(portal_t *p, const char *token)
{
    for (const char *c = token; *c; c++)
        if (*c == '"' || *c == '\\')
            return;                                  /* kutilmagan belgi: JSON buzilmasin */
    mkdir_p(p->token_file);
    int fd = open(p->token_file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        log_msg("Ruxsat tokenini saqlab bo'lmadi: %s", strerror(errno));
        return;
    }
    dprintf(fd, "{\"restore_token\": \"%s\", \"types\": %u}", token, DEVICE_TYPES);
    fchmod(fd, 0600);
    close(fd);
}

/* ---------------- Request.Response ---------------- */

static void copy_str(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%s", src ? src : "");
}

static int on_response(sd_bus_message *m, void *userdata, sd_bus_error *ret_error)
{
    (void)ret_error;
    portal_t *p = userdata;
    uint32_t code = 2;
    if (sd_bus_message_read(m, "u", &code) < 0)
        return 0;
    p->code = code;
    p->got = true;
    if (sd_bus_message_enter_container(m, 'a', "{sv}") < 0)
        return 0;
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *key = NULL, *contents = NULL;
        char type;
        sd_bus_message_read(m, "s", &key);
        sd_bus_message_peek_type(m, &type, &contents);
        if (key && contents && (!strcmp(contents, "s") || !strcmp(contents, "o"))
            && (!strcmp(key, "session_handle") || !strcmp(key, "restore_token"))) {
            const char *v = NULL;
            sd_bus_message_read(m, "v", contents, &v);
            if (!strcmp(key, "session_handle"))
                copy_str(p->session_handle, sizeof p->session_handle, v);
            else
                copy_str(p->restore_token, sizeof p->restore_token, v);
        } else if (key && contents && !strcmp(key, "devices") && !strcmp(contents, "u")) {
            sd_bus_message_read(m, "v", "u", &p->devices);
            p->has_devices = true;
        } else {
            sd_bus_message_skip(m, "v");
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return 0;
}

static void next_token(portal_t *p, char *out, size_t n)
{
    snprintf(out, n, "jarvisc%ldx%u", (long)getpid(), ++p->n);
}

/* So'rov oldidan signalga obuna bo'lish (javob tez kelsa ham o'tkazib yubormaslik uchun). */
static int subscribe(portal_t *p, const char *token, sd_bus_slot **slot)
{
    char path[512];
    snprintf(path, sizeof path, "/org/freedesktop/portal/desktop/request/%s/%s", p->sender, token);
    p->got = false;
    p->code = 2;
    p->has_devices = false;
    p->session_handle[0] = p->restore_token[0] = '\0';
    return sd_bus_match_signal(p->bus, slot, NULL, path, "org.freedesktop.portal.Request", "Response",
                               on_response, p);
}

static int wait_response(portal_t *p, double timeout, char *err, size_t errsz)
{
    double end = now_monotonic() + timeout;
    while (!p->got) {
        int r = sd_bus_process(p->bus, NULL);
        if (r < 0) {
            snprintf(err, errsz, "D-Bus: %s", strerror(-r));
            return -1;
        }
        if (r > 0)
            continue;
        double left = end - now_monotonic();
        if (left <= 0) {
            snprintf(err, errsz, "portal javob bermadi (vaqt tugadi)");
            return -1;
        }
        r = sd_bus_wait(p->bus, (uint64_t)(left * 1e6));
        if (r < 0 && r != -EINTR) {
            snprintf(err, errsz, "D-Bus kutish: %s", strerror(-r));
            return -1;
        }
    }
    if (p->code == 1) {
        snprintf(err, errsz, "foydalanuvchi ruxsat bermadi");
        return -1;
    }
    if (p->code != 0) {
        snprintf(err, errsz, "portal xatosi (kod %u)", p->code);
        return -1;
    }
    return 0;
}

static int call_error(sd_bus_error *e, int r, char *err, size_t errsz, const char *what)
{
    snprintf(err, errsz, "%s: %s", what, e->message ? e->message : strerror(-r));
    sd_bus_error_free(e);
    return -1;
}

/* CreateSession + SelectDevices (ruxsat dialogi hali chiqmaydi). */
static int create_and_select(portal_t *p, char *err, size_t errsz)
{
    int r = sd_bus_open_user(&p->bus);
    if (r < 0) {
        snprintf(err, errsz, "foydalanuvchi D-Bus'iga ulanib bo'lmadi: %s", strerror(-r));
        return -1;
    }
    const char *unique = NULL;
    sd_bus_get_unique_name(p->bus, &unique);
    copy_str(p->sender, sizeof p->sender, unique && unique[0] == ':' ? unique + 1 : unique);
    for (char *c = p->sender; *c; c++)
        if (*c == '.')
            *c = '_';

    char tok[64], stok[72];
    sd_bus_slot *slot = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;

    next_token(p, tok, sizeof tok);
    snprintf(stok, sizeof stok, "%ss", tok);
    if ((r = subscribe(p, tok, &slot)) < 0)
        return snprintf(err, errsz, "obuna: %s", strerror(-r)), -1;
    r = sd_bus_call_method(p->bus, DEST, OBJ, RD, "CreateSession", &e, NULL, "a{sv}", 2,
                           "handle_token", "s", tok, "session_handle_token", "s", stok);
    if (r < 0) {
        sd_bus_slot_unref(slot);
        return call_error(&e, r, err, errsz, "CreateSession");
    }
    r = wait_response(p, 30, err, errsz);
    sd_bus_slot_unref(slot);
    if (r < 0)
        return -1;
    copy_str(p->session, sizeof p->session, p->session_handle);

    char saved[512];
    bool has_saved = load_token(p, saved, sizeof saved);
    next_token(p, tok, sizeof tok);
    if ((r = subscribe(p, tok, &slot)) < 0)
        return snprintf(err, errsz, "obuna: %s", strerror(-r)), -1;
    if (has_saved)
        r = sd_bus_call_method(p->bus, DEST, OBJ, RD, "SelectDevices", &e, NULL, "oa{sv}", p->session, 4,
                               "handle_token", "s", tok, "types", "u", DEVICE_TYPES, "persist_mode", "u", 2u,
                               "restore_token", "s", saved);
    else
        r = sd_bus_call_method(p->bus, DEST, OBJ, RD, "SelectDevices", &e, NULL, "oa{sv}", p->session, 3,
                               "handle_token", "s", tok, "types", "u", DEVICE_TYPES, "persist_mode", "u", 2u);
    if (r < 0) {
        sd_bus_slot_unref(slot);
        return call_error(&e, r, err, errsz, "SelectDevices");
    }
    r = wait_response(p, 30, err, errsz);
    sd_bus_slot_unref(slot);
    return r;
}

static int portal_start(void *impl, char *err, size_t errsz)
{
    portal_t *p = impl;
    if (create_and_select(p, err, errsz) < 0)
        return -1;
    char tok[64];
    sd_bus_slot *slot = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    next_token(p, tok, sizeof tok);
    int r = subscribe(p, tok, &slot);
    if (r < 0)
        return snprintf(err, errsz, "obuna: %s", strerror(-r)), -1;
    r = sd_bus_call_method(p->bus, DEST, OBJ, RD, "Start", &e, NULL, "osa{sv}", p->session, "", 1,
                           "handle_token", "s", tok);
    if (r < 0) {
        sd_bus_slot_unref(slot);
        return call_error(&e, r, err, errsz, "Start");
    }
    r = wait_response(p, 180, err, errsz);          /* foydalanuvchi dialogda javob beradi */
    sd_bus_slot_unref(slot);
    if (r < 0)
        return -1;
    uint32_t devices = p->has_devices ? p->devices : DEVICE_TYPES;
    if (!(devices & DEVICE_KEYBOARD)) {
        snprintf(err, errsz, "klaviatura ruxsati berilmadi");
        return -1;
    }
    if (!(devices & DEVICE_POINTER))
        log_msg("Ogohlantirish: sichqoncha ruxsati berilmadi (kursor/skroll ishlamaydi)");
    if (p->restore_token[0])
        save_token(p, p->restore_token);
    return 0;
}

/* ---------------- kiritish ---------------- */

static int portal_key(void *impl, const key_def_t *k, bool down)
{
    portal_t *p = impl;
    return sd_bus_call_method(p->bus, DEST, OBJ, RD, "NotifyKeyboardKeysym", NULL, NULL, "oa{sv}iu",
                              p->session, 0, (int32_t)k->keysym, (uint32_t)(down ? 1 : 0)) < 0 ? -1 : 0;
}

static int portal_button(void *impl, int code, bool down)
{
    portal_t *p = impl;
    return sd_bus_call_method(p->bus, DEST, OBJ, RD, "NotifyPointerButton", NULL, NULL, "oa{sv}iu",
                              p->session, 0, (int32_t)code, (uint32_t)(down ? 1 : 0)) < 0 ? -1 : 0;
}

static int portal_motion(void *impl, double dx, double dy)
{
    portal_t *p = impl;
    return sd_bus_call_method(p->bus, DEST, OBJ, RD, "NotifyPointerMotion", NULL, NULL, "oa{sv}dd",
                              p->session, 0, dx, dy) < 0 ? -1 : 0;
}

static int portal_scroll(void *impl, int steps)
{
    portal_t *p = impl;
    return sd_bus_call_method(p->bus, DEST, OBJ, RD, "NotifyPointerAxisDiscrete", NULL, NULL, "oa{sv}ui",
                              p->session, 0, 0u /* vertikal o'q */, (int32_t)steps) < 0 ? -1 : 0;
}

static void portal_close(void *impl)
{
    portal_t *p = impl;
    if (!p)
        return;
    if (p->bus && p->session[0])
        sd_bus_call_method(p->bus, DEST, p->session, "org.freedesktop.portal.Session", "Close", NULL, NULL, NULL);
    if (p->bus)
        sd_bus_flush_close_unref(p->bus);
    free(p);
}

const input_ops_t PORTAL_OPS = {
    .name = "portal",
    .start = portal_start,
    .key = portal_key,
    .button = portal_button,
    .motion = portal_motion,
    .scroll = portal_scroll,
    .close = portal_close,
};

/* Test uchun: faqat seans yaratish va qurilma tanlash (dialog chiqmaydi). */
int portal_selftest(char *err, size_t errsz);
int portal_selftest(char *err, size_t errsz)
{
    portal_t *p = portal_new("/nonexistent/jarvis-selftest.token");
    if (!p)
        return -1;
    int r = create_and_select(p, err, errsz);
    portal_close(p);
    return r;
}
