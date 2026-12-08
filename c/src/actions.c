/* actions.c — tizim amallari (input_backend/system_actions.py ning C nusxasi). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "actions.h"

#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "common.h"
#include "proc.h"

#define SINK "@DEFAULT_AUDIO_SINK@"

/* ---------------- yordamchilar ---------------- */

static void say(sys_actions_t *a, bool log, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(sys_actions_t *a, bool log, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->last_message, sizeof a->last_message, fmt, ap);
    va_end(ap);
    a->last_message_t = now_monotonic();
    if (log)
        log_msg("%s", a->last_message);
}

static void dry(sys_actions_t *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void dry(sys_actions_t *a, const char *fmt, ...)
{
    FILE *o = a->dry_out ? a->dry_out : stdout;
    va_list ap;
    va_start(ap, fmt);
    fputs("ACTION ", o);
    vfprintf(o, fmt, ap);
    fputc('\n', o);
    fflush(o);
    va_end(ap);
}

#define RUN(timeout, ...) run_cmd((char *const[]){ __VA_ARGS__, NULL }, NULL, 0, timeout)

/* Tayyor kiritish qatlami yoki NULL (tayyor bo'lmasa sababini vaqti-vaqti bilan aytadi). */
static input_backend_t *need_input(sys_actions_t *a)
{
    if (a->dry_run || !a->in)
        return NULL;
    if (input_ready(a->in))
        return a->in;
    in_state_t s = input_state(a->in);
    if (s == IN_IDLE)
        input_start_async(a->in);
    double now = now_monotonic();
    if (now - a->last_wait_log > 5) {
        a->last_wait_log = now;
        if (s == IN_FAILED)
            say(a, true, "Klaviatura/sichqoncha: kiritish ishlamayapti: %s", a->in->error);
        else
            say(a, true, "Klaviatura/sichqoncha: ruxsat kutilmoqda (dialogda 'Allow'/'Ruxsat' bosing)");
    }
    return NULL;
}

static bool combo(input_backend_t *b, int n, ...)
{
    const char *names[4];
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n && i < 4; i++)
        names[i] = va_arg(ap, const char *);
    va_end(ap);
    return input_combo(b, names, n);
}

/* ---------------- ovoz va media ---------------- */

static void a_volume(void *ctx, int steps)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "volume %d", steps); return; }
    int pct = abs(steps) * a->cfg->volume.percent;
    char arg[16];
    int rc;
    if (steps > 0) {
        RUN(3000, "wpctl", "set-mute", SINK, "0");
        snprintf(arg, sizeof arg, "%d%%+", pct);
        rc = RUN(3000, "wpctl", "set-volume", "-l", "1.0", SINK, arg);
    } else {
        snprintf(arg, sizeof arg, "%d%%-", pct);
        rc = RUN(3000, "wpctl", "set-volume", SINK, arg);
    }
    if (rc == 0)
        say(a, true, "Ovoz %c%d%%", steps > 0 ? '+' : '-', pct);
    else
        say(a, true, "Ovozni o'zgartirib bo'lmadi (wpctl)");
}

static void a_mute_toggle(void *ctx)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "mute_toggle"); return; }
    if (RUN(3000, "wpctl", "set-mute", SINK, "toggle") == 0)
        say(a, true, "Ovoz: o'chirish/yoqish");
    else
        say(a, true, "Mute ishlamadi (wpctl)");
}

static void a_play_pause(void *ctx)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "play_pause"); return; }
    if (have_cmd("playerctl") && RUN(3000, "playerctl", "play-pause") == 0)
        { say(a, true, "Musiqa: play/pause"); return; }
    /* MPRIS: D-Bus'da ro'yxatdan o'tgan pleyerlar (brauzer, Spotify, VLC...) */
    char out[8192];
    if (run_cmd((char *const[]){ "busctl", "--user", "list", "--no-legend", NULL }, out, sizeof out, 3000) == 0) {
        char *save = NULL;
        for (char *ln = strtok_r(out, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
            if (strncmp(ln, "org.mpris.MediaPlayer2.", 23) != 0)
                continue;
            char name[256];
            sscanf(ln, "%255s", name);
            if (RUN(3000, "busctl", "--user", "call", name, "/org/mpris/MediaPlayer2",
                    "org.mpris.MediaPlayer2.Player", "PlayPause") == 0)
                { say(a, true, "Musiqa: play/pause"); return; }
            break;
        }
    }
    input_backend_t *b = need_input(a);
    if (b && combo(b, 1, "AudioPlay"))
        { say(a, true, "Musiqa: play/pause (media tugmasi)"); return; }
    say(a, true, "Ijro etilayotgan pleyer topilmadi");
}

/* ---------------- ilova ochish ---------------- */

static int cmp_str(const void *x, const void *y)
{
    return strcmp(*(char *const *)x, *(char *const *)y);
}

int find_desktop_file(const config_t *cfg, char *out, size_t outsz)
{
    const char *home = getenv("HOME");
    char dirs[5][512];
    snprintf(dirs[0], 512, "/usr/share/applications");
    snprintf(dirs[1], 512, "/var/lib/snapd/desktop/applications");
    snprintf(dirs[2], 512, "/var/lib/flatpak/exports/share/applications");
    snprintf(dirs[3], 512, "%s/.local/share/flatpak/exports/share/applications", home ? home : "");
    snprintf(dirs[4], 512, "%s/.local/share/applications", home ? home : "");
    for (int d = 0; d < 5; d++) {
        DIR *dir = opendir(dirs[d]);
        if (!dir)
            continue;
        char *names[2048];
        int n = 0;
        struct dirent *e;
        while ((e = readdir(dir)) && n < 2048) {
            size_t len = strlen(e->d_name);
            if (len > 8 && !strcmp(e->d_name + len - 8, ".desktop"))
                names[n++] = strdup(e->d_name);
        }
        closedir(dir);
        qsort(names, (size_t)n, sizeof names[0], cmp_str);   /* Python'dagi sorted() kabi */
        int found = -1;
        for (int i = 0; i < n && found < 0; i++)
            for (int k = 0; k < cfg->telegram.n; k++)
                if (!strncasecmp(names[i], cfg->telegram.items[k], strlen(cfg->telegram.items[k]))) {
                    found = i;
                    break;
                }
        if (found >= 0)
            snprintf(out, outsz, "%s/%s", dirs[d], names[found]);
        for (int i = 0; i < n; i++)
            free(names[i]);
        if (found >= 0)
            return 0;
    }
    return -1;
}

static void a_open_telegram(void *ctx)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "open_telegram"); return; }
    char path[1024];
    if (find_desktop_file(a->cfg, path, sizeof path) != 0)
        { say(a, true, "Telegram topilmadi"); return; }
    if (RUN(10000, "gio", "launch", path) == 0)
        say(a, true, "Telegram ochildi");
    else
        say(a, true, "Telegramni ochib bo'lmadi");
}

static void a_notify(void *ctx, const char *text)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "notify %s", text); return; }
    say(a, true, "%s", text);
    if (a->cfg->notify && have_cmd("notify-send"))
        RUN(3000, "notify-send", "-a", "Jarvis", "Jarvis", (char *)text);
}

/* ---------------- oynalar ---------------- */

/* GNOME Overview hozir ochiqmi: 1/0, bilib bo'lmasa -1. */
static int overview_active(void)
{
    char out[256];
    char *const argv[] = { "gdbus", "call", "--session", "--dest", "org.gnome.Shell", "--object-path",
                           "/org/gnome/Shell", "--method", "org.freedesktop.DBus.Properties.Get",
                           "org.gnome.Shell", "OverviewActive", NULL };
    if (run_cmd(argv, out, sizeof out, 1000) != 0)
        return -1;
    if (strstr(out, "true"))
        return 1;
    if (strstr(out, "false"))
        return 0;
    return -1;
}

static void a_overview(void *ctx, bool open)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "overview %d", open ? 1 : 0); return; }
    input_backend_t *b = need_input(a);
    if (!b)
        return;
    int active = overview_active();
    if (active < 0)
        active = a->overview_open;      /* GNOME javob bermadi: eslab qolingan holat */
    if ((int)open == active) {
        a->overview_open = active;
        { say(a, true, active ? "Oynalar ro'yxati allaqachon ochiq" : "Oynalar ro'yxati ochiq emas"); return; }
    }
    if (combo(b, 1, "Super")) {
        a->overview_open = open;
        say(a, true, open ? "Barcha oynalar" : "Oynalar ro'yxati yopildi");
    } else {
        say(a, true, "Tugma bosib bo'lmadi");
    }
}

static void a_window_step(void *ctx, bool forward)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "window_step %d", forward ? 1 : 0); return; }
    input_backend_t *b = need_input(a);
    if (!b)
        return;
    if (!input_is_down(b, "Alt"))
        input_key_down(b, "Alt");             /* Alt ushlab turiladi: GNOME oyna tanlagichi ochiq qoladi */
    bool ok = forward ? combo(b, 1, "Tab") : combo(b, 2, "Shift", "Tab");
    a->overview_open = false;
    say(a, true, ok ? (forward ? "Keyingi oyna" : "Oldingi oyna") : "Tugma bosib bo'lmadi");
}

static void a_window_release(void *ctx)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "window_release"); return; }
    if (input_ready(a->in) && input_is_down(a->in, "Alt")) {
        input_key_up(a->in, "Alt");
        say(a, true, "Oyna tanlandi");
    }
}

static void a_swipe(void *ctx, const char *direction)
{
    sys_actions_t *a = ctx;
    const char *action = !strcmp(direction, "up") ? a->cfg->swipe.up
                       : !strcmp(direction, "down") ? a->cfg->swipe.down
                       : !strcmp(direction, "left") ? a->cfg->swipe.left
                       : a->cfg->swipe.right;
    if (a->dry_run)
        { dry(a, "swipe %s", direction); return; }
    if (!strcmp(action, "none"))
        return;
    if (!strcmp(action, "overview") || !strcmp(action, "overview_close"))
        { a_overview(ctx, !strcmp(action, "overview")); return; }
    input_backend_t *b = need_input(a);
    if (!b)
        return;
    bool ok;
    const char *msg;
    if (!strcmp(action, "window_next")) {
        ok = combo(b, 2, "Alt", "Tab");
        msg = "Keyingi oyna";
    } else if (!strcmp(action, "window_prev")) {
        ok = combo(b, 3, "Alt", "Shift", "Tab");
        msg = "Oldingi oyna";
    } else if (!strcmp(action, "workspace_left")) {
        ok = combo(b, 3, "Ctrl", "Alt", "Left");
        msg = "Chap ish stoli";
    } else if (!strcmp(action, "workspace_right")) {
        ok = combo(b, 3, "Ctrl", "Alt", "Right");
        msg = "O'ng ish stoli";
    } else {
        { say(a, true, "Noma'lum siltash amali: %s", action); return; }
    }
    a->overview_open = false;
    say(a, true, "%s", ok ? msg : "Tugma bosib bo'lmadi");
}

/* ---------------- klaviatura / sichqoncha ---------------- */

static void a_scroll(void *ctx, int steps)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "scroll %d", steps); return; }
    input_backend_t *b = need_input(a);
    if (b && input_scroll(b, steps))
        say(a, false, "Skroll");
}

static void a_zoom(void *ctx, int steps)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "zoom %d", steps); return; }
    input_backend_t *b = need_input(a);
    if (!b)
        return;
    bool ok = true;
    if (!strcmp(a->cfg->zoom.method, "ctrl_keys")) {
        for (int i = 0; i < abs(steps); i++)
            ok = combo(b, 2, "Ctrl", steps > 0 ? "equal" : "minus") && ok;
    } else {                             /* Ctrl + g'ildirak (yuqoriga = kattalashtirish) */
        ok = input_key_down(b, "Ctrl");
        ok = input_scroll(b, -steps) && ok;
        input_key_up(b, "Ctrl");
    }
    say(a, true, "%s", ok ? (steps > 0 ? "Zoom +" : "Zoom -") : "Zoom ishlamadi");
}

static void a_pointer_move(void *ctx, double dx, double dy)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "pointer_move %.6f %.6f", dx, dy); return; }
    input_backend_t *b = need_input(a);
    if (b)
        input_motion(b, dx, dy);
}

static void a_button(void *ctx, const char *name, bool down)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "button %s %d", name, down ? 1 : 0); return; }
    input_backend_t *b = need_input(a);
    if (b && input_button(b, name, down))
        say(a, true, "%s", !strcmp(name, "left") ? (down ? "Drag boshlandi" : "Drag tugadi") : name);
}

static void a_click(void *ctx, const char *name)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "click %s", name); return; }
    input_backend_t *b = need_input(a);
    if (b && input_click(b, name))
        say(a, true, "%s", !strcmp(name, "left") ? "Chap klik" : "O'ng klik");
}

static void a_release_all(void *ctx)
{
    sys_actions_t *a = ctx;
    if (a->dry_run)
        { dry(a, "release_all"); return; }
    if (input_ready(a->in))
        input_release_all(a->in);
}

const actions_if_t SYS_ACTIONS = {
    .volume = a_volume,
    .scroll = a_scroll,
    .swipe = a_swipe,
    .pointer_move = a_pointer_move,
    .button = a_button,
    .click = a_click,
    .zoom = a_zoom,
    .mute_toggle = a_mute_toggle,
    .play_pause = a_play_pause,
    .open_telegram = a_open_telegram,
    .release_all = a_release_all,
    .notify = a_notify,
    .overview = a_overview,
    .window_step = a_window_step,
    .window_release = a_window_release,
};

void sys_actions_init(sys_actions_t *a, const config_t *cfg, input_backend_t *in, bool dry_run, FILE *dry_out)
{
    memset(a, 0, sizeof *a);
    a->cfg = cfg;
    a->in = in;
    a->dry_run = dry_run;
    a->dry_out = dry_out;
    a->last_wait_log = -1e9;
}
