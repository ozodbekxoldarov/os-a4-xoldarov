/* input.c — kiritish qatlamining umumiy qismi (input_backend/base.py ning C nusxasi). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"

/* tugma nomi -> X11 keysym (portal uchun) va evdev kodi (uinput uchun) */
static const key_def_t KEYS[] = {
    { "Alt", 0xFFE9, 56 },       { "Shift", 0xFFE1, 42 },      { "Ctrl", 0xFFE3, 29 },
    { "Super", 0xFFEB, 125 },    { "Tab", 0xFF09, 15 },        { "Escape", 0xFF1B, 1 },
    { "Left", 0xFF51, 105 },     { "Right", 0xFF53, 106 },     { "Up", 0xFF52, 103 },
    { "Down", 0xFF54, 108 },     { "Page_Up", 0xFF55, 104 },   { "Page_Down", 0xFF56, 109 },
    { "equal", 0x003D, 13 },     { "minus", 0x002D, 12 },      { "AudioPlay", 0x1008FF14, 164 },
    { "AudioMute", 0x1008FF12, 113 }, { "AudioLowerVolume", 0x1008FF11, 114 },
    { "AudioRaiseVolume", 0x1008FF13, 115 },
};

const key_def_t *key_find(const char *name)
{
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
        if (!strcmp(KEYS[i].name, name))
            return &KEYS[i];
    return NULL;
}

int button_code(const char *name)
{
    if (!strcmp(name, "left"))
        return 0x110;
    if (!strcmp(name, "right"))
        return 0x111;
    if (!strcmp(name, "middle"))
        return 0x112;
    return -1;
}

static int button_bit(const char *name)
{
    return !strcmp(name, "left") ? 1 : !strcmp(name, "right") ? 2 : 4;
}

input_backend_t *input_create(const config_t *cfg)
{
    const char *kind = cfg->input.backend;
    if (!strcmp(kind, "none"))
        return NULL;
    input_backend_t *b = calloc(1, sizeof *b);
    if (!b)
        return NULL;
    pthread_mutex_init(&b->lock, NULL);
    atomic_store(&b->state, IN_IDLE);
    bool portal = !strcmp(kind, "portal") || !strcmp(kind, "auto");
    bool uinput = !strcmp(kind, "uinput") || !strcmp(kind, "auto");
    if (!portal && !uinput) {
        log_msg("Noma'lum input.backend: %s (auto ishlatiladi)", kind);
        portal = uinput = true;
    }
    if (portal) {
        b->cand_ops[b->ncand] = &PORTAL_OPS;
        b->cand_impl[b->ncand++] = portal_new(cfg->input.token_file);
    }
    if (uinput) {
        b->cand_ops[b->ncand] = &UINPUT_OPS;
        b->cand_impl[b->ncand++] = uinput_new();
    }
    snprintf(b->name, sizeof b->name, "%.31s", kind);
    return b;
}

/* Ulanish oqimi: nomzodlarni tartib bilan sinaydi (ruxsat dialogi shu yerda kutiladi). */
static void *start_thread(void *arg)
{
    input_backend_t *b = arg;
    char all[256] = "";
    for (int i = 0; i < b->ncand; i++) {
        char err[200] = "";
        if (b->cand_ops[i]->start(b->cand_impl[i], err, sizeof err) == 0) {
            pthread_mutex_lock(&b->lock);
            b->ops = b->cand_ops[i];
            b->impl = b->cand_impl[i];
            snprintf(b->name, sizeof b->name, "%.31s", b->ops->name);
            pthread_mutex_unlock(&b->lock);
            atomic_store(&b->state, IN_READY);
            log_msg("Kiritish tayyor: %s", b->name);
            return NULL;
        }
        log_msg("Kiritish (%s) ulanmadi: %s", b->cand_ops[i]->name, err);
        size_t len = strlen(all);
        snprintf(all + len, sizeof all - len, "%s%s: %s", len ? " | " : "", b->cand_ops[i]->name, err);
    }
    snprintf(b->error, sizeof b->error, "%s", all);
    atomic_store(&b->state, IN_FAILED);
    return NULL;
}

void input_start_async(input_backend_t *b)
{
    int expected = IN_IDLE;
    if (!b || !atomic_compare_exchange_strong(&b->state, &expected, IN_CONNECTING))
        return;
    if (pthread_create(&b->thread, NULL, start_thread, b) == 0) {
        b->thread_started = true;
    } else {
        snprintf(b->error, sizeof b->error, "oqim yaratilmadi");
        atomic_store(&b->state, IN_FAILED);
    }
}

bool input_ready(input_backend_t *b)
{
    return b && atomic_load(&b->state) == IN_READY;
}

in_state_t input_state(input_backend_t *b)
{
    return b ? (in_state_t)atomic_load(&b->state) : IN_FAILED;
}

/* Xato bo'lsa backend "ishlamaydi" holatiga o'tadi. */
static bool check(input_backend_t *b, int rc, const char *what)
{
    if (rc == 0)
        return true;
    snprintf(b->error, sizeof b->error, "%s xatosi (%d)", what, rc);
    atomic_store(&b->state, IN_FAILED);
    log_msg("Kiritish xatosi (%s): %s", b->name, b->error);
    return false;
}

bool input_key_down(input_backend_t *b, const char *name)
{
    const key_def_t *k = key_find(name);
    if (!k || !input_ready(b))
        return false;
    pthread_mutex_lock(&b->lock);
    bool ok = check(b, b->ops->key(b->impl, k, true), "tugma");
    if (ok && !input_is_down(b, name) && b->nkeys < IN_MAX_KEYS)
        b->keys_down[b->nkeys++] = k->name;
    pthread_mutex_unlock(&b->lock);
    return ok;
}

bool input_key_up(input_backend_t *b, const char *name)
{
    const key_def_t *k = key_find(name);
    if (!k || !b)
        return false;
    pthread_mutex_lock(&b->lock);
    bool ok = input_ready(b) && check(b, b->ops->key(b->impl, k, false), "tugma");
    for (int i = 0; i < b->nkeys; i++)
        if (!strcmp(b->keys_down[i], k->name)) {
            memmove(&b->keys_down[i], &b->keys_down[i + 1], (size_t)(b->nkeys - i - 1) * sizeof(char *));
            b->nkeys--;
            break;
        }
    pthread_mutex_unlock(&b->lock);
    return ok;
}

bool input_is_down(input_backend_t *b, const char *name)
{
    if (!b)
        return false;
    for (int i = 0; i < b->nkeys; i++)
        if (!strcmp(b->keys_down[i], name))
            return true;
    return false;
}

bool input_combo(input_backend_t *b, const char *const *names, int n)
{
    if (!input_ready(b))
        return false;
    bool ok = true;
    for (int i = 0; i < n; i++) {
        ok = input_key_down(b, names[i]) && ok;
        sleep_sec(0.02);
    }
    for (int i = n - 1; i >= 0; i--) {
        ok = input_key_up(b, names[i]) && ok;
        sleep_sec(0.02);
    }
    return ok;
}

bool input_button(input_backend_t *b, const char *name, bool down)
{
    int code = button_code(name);
    if (code < 0 || !b)
        return false;
    pthread_mutex_lock(&b->lock);
    bool ok = input_ready(b) && check(b, b->ops->button(b->impl, code, down), "sichqoncha tugmasi");
    if (down && ok)
        b->buttons_down |= (unsigned)button_bit(name);
    if (!down)
        b->buttons_down &= ~(unsigned)button_bit(name);
    pthread_mutex_unlock(&b->lock);
    return ok;
}

bool input_click(input_backend_t *b, const char *name)
{
    bool ok = input_button(b, name, true);
    sleep_sec(0.02);
    return input_button(b, name, false) && ok;
}

bool input_motion(input_backend_t *b, double dx, double dy)
{
    if (!input_ready(b))
        return false;
    pthread_mutex_lock(&b->lock);
    bool ok = check(b, b->ops->motion(b->impl, dx, dy), "kursor");
    pthread_mutex_unlock(&b->lock);
    return ok;
}

bool input_scroll(input_backend_t *b, int steps)
{
    if (!steps || !input_ready(b))
        return false;
    pthread_mutex_lock(&b->lock);
    bool ok = check(b, b->ops->scroll(b->impl, steps), "skroll");
    pthread_mutex_unlock(&b->lock);
    return ok;
}

void input_release_all(input_backend_t *b)
{
    if (!b)
        return;
    static const char *names[3] = { "left", "right", "middle" };
    for (int i = 0; i < 3; i++)
        if (b->buttons_down & (1u << i))
            input_button(b, names[i], false);
    while (b->nkeys > 0)
        input_key_up(b, b->keys_down[b->nkeys - 1]);
}

void input_destroy(input_backend_t *b)
{
    if (!b)
        return;
    if (b->thread_started && atomic_load(&b->state) != IN_CONNECTING)
        pthread_join(b->thread, NULL);
    else if (b->thread_started)
        pthread_detach(b->thread);    /* ruxsat dialogi hali ochiq: oqimni kutib o'tirmaymiz */
    if (input_ready(b))
        input_release_all(b);
    if (atomic_load(&b->state) != IN_CONNECTING) {
        for (int i = 0; i < b->ncand; i++)
            b->cand_ops[i]->close(b->cand_impl[i]);
        pthread_mutex_destroy(&b->lock);
        free(b);
    }
}
