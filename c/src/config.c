/*
 * config.c — config.yaml ning soddalashtirilgan o'quvchisi (tashqi kutubxonasiz).
 *
 * Har bir qator "kalit: qiymat" yoki bo'lim sarlavhasi "kalit:". Ichma-ichlik bo'sh joylar
 * (indent) bilan aniqlanadi va "gestures.pinch.on" kabi nuqtali kalitga aylanadi. Keyin
 * TABLE bo'yicha config_t ning tegishli maydoniga yoziladi (offsetof orqali).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef enum { T_DOUBLE, T_INT, T_BOOL, T_STR, T_LIST } ftype_t;

typedef struct {
    const char *key;
    ftype_t type;
    size_t off;
    size_t size;   /* T_STR uchun bufer hajmi */
} entry_t;

#define FIELD_SIZE(f) sizeof(((config_t *)0)->f)
#define D(k, f) { k, T_DOUBLE, offsetof(config_t, f), 0 }
#define I(k, f) { k, T_INT, offsetof(config_t, f), 0 }
#define B(k, f) { k, T_BOOL, offsetof(config_t, f), 0 }
#define S(k, f) { k, T_STR, offsetof(config_t, f), FIELD_SIZE(f) }

static const entry_t TABLE[] = {
    I("model.num_hands", num_hands),
    D("filter.min_cutoff", filter.min_cutoff), D("filter.beta", filter.beta),
    D("filter.d_cutoff", filter.d_cutoff), D("filter.pose_min_cutoff", filter.pose_min_cutoff),
    D("filter.pose_beta", filter.pose_beta),
    D("gestures.finger.bend_on", finger.bend_on), D("gestures.finger.bend_off", finger.bend_off),
    D("gestures.finger.reach_on", finger.reach_on), D("gestures.finger.reach_off", finger.reach_off),
    D("gestures.thumb.bend_on", thumb.bend_on), D("gestures.thumb.bend_off", thumb.bend_off),
    D("gestures.thumb.out_on", thumb.out_on), D("gestures.thumb.out_off", thumb.out_off),
    D("gestures.thumb.up_max_angle", thumb.up_max_angle),
    D("gestures.pinch.on", pinch.on), D("gestures.pinch.off", pinch.off),
    D("gestures.pinch.min_index_reach", pinch.min_index_reach),
    D("timing.enter_sec", timing.enter_sec), D("timing.exit_sec", timing.exit_sec),
    D("timing.lost_sec", timing.lost_sec), D("timing.static_hold", timing.static_hold),
    D("timing.static_cooldown", timing.static_cooldown), D("timing.sleep_hold", timing.sleep_hold),
    D("timing.mute_hold", timing.mute_hold), D("timing.zoom_enter", timing.zoom_enter),
    D("volume.step", volume.step), I("volume.percent", volume.percent),
    D("scroll.gain", scroll.gain), D("scroll.accel", scroll.accel), D("scroll.deadzone", scroll.deadzone),
    I("scroll.max_per_frame", scroll.max_per_frame), B("scroll.natural", scroll.natural),
    B("switch.enabled", sw.enabled), D("switch.enter_sec", sw.enter_sec), D("switch.step", sw.step),
    D("switch.vertical", sw.vertical), D("switch.vertical_cooldown", sw.vertical_cooldown),
    B("swipe.enabled", swipe.enabled), D("swipe.distance", swipe.distance), D("swipe.window", swipe.window),
    D("swipe.dominance", swipe.dominance), D("swipe.cooldown", swipe.cooldown),
    S("swipe.up", swipe.up), S("swipe.down", swipe.down), S("swipe.left", swipe.left),
    S("swipe.right", swipe.right),
    B("cursor.enabled", cursor.enabled), D("cursor.speed", cursor.speed), D("cursor.accel", cursor.accel),
    D("cursor.deadzone", cursor.deadzone), D("cursor.drag_hold", cursor.drag_hold),
    D("cursor.freeze_sec", cursor.freeze_sec), D("cursor.right_click_max", cursor.right_click_max),
    D("zoom.step", zoom.step), S("zoom.method", zoom.method),
    { "apps.telegram", T_LIST, offsetof(config_t, telegram), 0 },
    S("input.backend", input.backend), S("input.token_file", input.token_file),
    B("notify", notify),
};

/* Bu bo'limlarni Python ko'rish jarayoni (bridge.py) ishlatadi. */
static const char *IGNORED_SECTIONS[] = { "camera", "model", "performance" };

static void set_str(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%s", src);
}

void config_defaults(config_t *c)
{
    memset(c, 0, sizeof *c);
    c->num_hands = 2;
    c->filter.min_cutoff = 1.5; c->filter.beta = 0.01; c->filter.d_cutoff = 1.0;
    c->filter.pose_min_cutoff = 4.0; c->filter.pose_beta = 0.05;
    c->finger.bend_on = 155; c->finger.bend_off = 125; c->finger.reach_on = 1.25; c->finger.reach_off = 1.10;
    c->thumb.bend_on = 145; c->thumb.bend_off = 120; c->thumb.out_on = 0.95; c->thumb.out_off = 0.75;
    c->thumb.up_max_angle = 55;
    c->pinch.on = 0.28; c->pinch.off = 0.38; c->pinch.min_index_reach = 1.1;
    c->timing.enter_sec = 0.12; c->timing.exit_sec = 0.3; c->timing.lost_sec = 0.3;
    c->timing.static_hold = 0.35; c->timing.static_cooldown = 1.3; c->timing.sleep_hold = 0.8;
    c->timing.mute_hold = 0.6; c->timing.zoom_enter = 0.15;
    c->volume.step = 0.35; c->volume.percent = 5;
    c->scroll.gain = 4.0; c->scroll.accel = 0.3; c->scroll.deadzone = 0.25; c->scroll.max_per_frame = 6;
    c->scroll.natural = true;
    c->sw.enabled = true; c->sw.enter_sec = 0.25; c->sw.step = 0.9; c->sw.vertical = 1.2;
    c->sw.vertical_cooldown = 0.4;
    c->swipe.enabled = true; c->swipe.distance = 1.6; c->swipe.window = 0.5; c->swipe.dominance = 1.5;
    c->swipe.cooldown = 0.8;
    set_str(c->swipe.up, CFG_STR, "overview");
    set_str(c->swipe.down, CFG_STR, "overview_close");
    set_str(c->swipe.left, CFG_STR, "window_prev");
    set_str(c->swipe.right, CFG_STR, "window_next");
    c->cursor.enabled = true; c->cursor.speed = 900; c->cursor.accel = 0.4; c->cursor.deadzone = 0.004;
    c->cursor.drag_hold = 0.4; c->cursor.freeze_sec = 0.12; c->cursor.right_click_max = 0.8;
    c->zoom.step = 0.15;
    set_str(c->zoom.method, CFG_STR, "ctrl_scroll");
    c->telegram.n = 3;
    set_str(c->telegram.items[0], CFG_STR, "telegram-desktop");
    set_str(c->telegram.items[1], CFG_STR, "org.telegram");
    set_str(c->telegram.items[2], CFG_STR, "telegram");
    set_str(c->input.backend, CFG_STR, "auto");
    set_str(c->input.token_file, sizeof c->input.token_file, "~/.local/state/jarvis/portal.token");
    c->notify = true;
}

/* ---------------- matn yordamchilari ---------------- */

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = '\0';
    return s;
}

static char *unquote(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
        s[n - 1] = '\0';
        return s + 1;
    }
    return s;
}

/* Qo'shtirnoq tashqarisidagi "#" dan keyingi izohni olib tashlaydi. */
static void strip_comment(char *s)
{
    char q = 0;
    for (char *p = s; *p; p++) {
        if (q) {
            if (*p == q)
                q = 0;
        } else if (*p == '"' || *p == '\'') {
            q = *p;
        } else if (*p == '#' && (p == s || isspace((unsigned char)p[-1]))) {
            *p = '\0';
            return;
        }
    }
}

/* Qo'shtirnoq tashqarisidagi, ortidan bo'sh joy yoki qator oxiri keladigan ":" ni topadi. */
static char *find_colon(char *s)
{
    char q = 0;
    for (char *p = s; *p; p++) {
        if (q) {
            if (*p == q)
                q = 0;
        } else if (*p == '"' || *p == '\'') {
            q = *p;
        } else if (*p == ':' && (p[1] == '\0' || isspace((unsigned char)p[1]))) {
            return p;
        }
    }
    return NULL;
}

static int parse_bool(const char *v, bool *out)
{
    if (!strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcasecmp(v, "on")) {
        *out = true;
        return 0;
    }
    if (!strcasecmp(v, "false") || !strcasecmp(v, "no") || !strcasecmp(v, "off")) {
        *out = false;
        return 0;
    }
    return -1;
}

static int apply(config_t *c, const char *key, char *val, char *err, size_t errsz)
{
    for (size_t i = 0; i < sizeof TABLE / sizeof TABLE[0]; i++) {
        const entry_t *e = &TABLE[i];
        if (strcmp(e->key, key) != 0)
            continue;
        char *field = (char *)c + e->off;
        char *end;
        errno = 0;
        switch (e->type) {
        case T_DOUBLE: {
            double d = strtod(val, &end);
            if (end == val || *trim(end) || errno) {
                snprintf(err, errsz, "'%.60s' son bo'lishi kerak: %.60s", key, val);
                return -1;
            }
            *(double *)field = d;
            return 0;
        }
        case T_INT: {
            long l = strtol(val, &end, 10);
            if (end == val || *trim(end) || errno) {
                snprintf(err, errsz, "'%.60s' butun son bo'lishi kerak: %.60s", key, val);
                return -1;
            }
            *(int *)field = (int)l;
            return 0;
        }
        case T_BOOL:
            if (parse_bool(val, (bool *)field) != 0) {
                snprintf(err, errsz, "'%.60s' true/false bo'lishi kerak: %.60s", key, val);
                return -1;
            }
            return 0;
        case T_STR: {
            char *s = unquote(val);
            if (strlen(s) >= e->size) {
                snprintf(err, errsz, "'%.60s' juda uzun", key);
                return -1;
            }
            set_str(field, e->size, s);
            return 0;
        }
        case T_LIST: {
            size_t n = strlen(val);
            if (n < 2 || val[0] != '[' || val[n - 1] != ']') {
                snprintf(err, errsz, "'%.60s' ro'yxat bo'lishi kerak: [a, b]", key);
                return -1;
            }
            val[n - 1] = '\0';
            int cnt = 0;
            char *save = NULL;
            for (char *tok = strtok_r(val + 1, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
                char *item = unquote(trim(tok));
                if (!*item)
                    continue;
                if (cnt >= CFG_MAX_LIST || strlen(item) >= CFG_STR) {
                    snprintf(err, errsz, "'%.60s' ro'yxati juda katta", key);
                    return -1;
                }
                set_str(c->telegram.items[cnt++], CFG_STR, item);
            }
            c->telegram.n = cnt;
            return 0;
        }
        }
    }
    for (size_t i = 0; i < sizeof IGNORED_SECTIONS / sizeof IGNORED_SECTIONS[0]; i++) {
        size_t n = strlen(IGNORED_SECTIONS[i]);
        if (!strncmp(key, IGNORED_SECTIONS[i], n) && key[n] == '.')
            return 0;
    }
    snprintf(err, errsz, "noma'lum sozlama '%.120s'", key);
    return -1;
}

int config_load(config_t *c, const char *path, char *err, size_t errsz)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(err, errsz, "%s ochilmadi: %s", path, strerror(errno));
        return -1;
    }
    struct { int indent; char key[64]; } stack[8];
    int depth = 0, lineno = 0, rc = 0;
    char line[1024];

    while (fgets(line, sizeof line, f)) {
        lineno++;
        strip_comment(line);
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = '\0';
        int ind = 0;
        while (line[ind] == ' ')
            ind++;
        if (line[ind] == '\t') {
            snprintf(err, errsz, "%d-qator: tab ishlatmang, bo'sh joy ishlating", lineno);
            rc = -1;
            break;
        }
        char *s = trim(line + ind);
        if (!*s)
            continue;
        char *colon = find_colon(s);
        if (!colon) {
            snprintf(err, errsz, "%d-qator: ':' topilmadi", lineno);
            rc = -1;
            break;
        }
        *colon = '\0';
        char *key = unquote(trim(s));
        char *val = trim(colon + 1);

        while (depth > 0 && stack[depth - 1].indent >= ind)
            depth--;
        if (!*val) {                          /* bo'lim sarlavhasi */
            if (depth >= 8) {
                snprintf(err, errsz, "%d-qator: juda chuqur ichma-ichlik", lineno);
                rc = -1;
                break;
            }
            stack[depth].indent = ind;
            set_str(stack[depth].key, sizeof stack[depth].key, key);
            depth++;
            continue;
        }
        char full[256] = "";
        for (int i = 0; i < depth; i++) {
            strncat(full, stack[i].key, sizeof full - strlen(full) - 1);
            strncat(full, ".", sizeof full - strlen(full) - 1);
        }
        strncat(full, key, sizeof full - strlen(full) - 1);

        char msg[256];
        if (apply(c, full, val, msg, sizeof msg) != 0) {
            snprintf(err, errsz, "config.yaml %d-qator: %.200s", lineno, msg);
            rc = -1;
            break;
        }
    }
    fclose(f);
    return rc;
}
