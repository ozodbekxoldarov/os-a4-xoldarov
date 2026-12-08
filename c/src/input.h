/*
 * input.h — klaviatura/sichqoncha kiritish qatlami.
 *
 * Ikki backend:
 *   portal - GNOME Wayland'ning rasmiy yo'li (XDG RemoteDesktop portal, sd-bus orqali D-Bus)
 *   uinput - Linux yadrosining virtual qurilmasi (/dev/uinput, ioctl), huquq kerak
 * "auto" rejimida avval portal, bo'lmasa uinput sinab ko'riladi.
 *
 * Ulanish (ruxsat dialogi) alohida oqimda bo'ladi. Bosilgan tugmalar ro'yxati saqlanadi, shuning
 * uchun input_release_all() xavfsizlik uchun hammasini qo'yib yuboradi.
 */
#ifndef JARVIS_INPUT_H
#define JARVIS_INPUT_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>

#include "config.h"

typedef struct { const char *name; unsigned keysym; int evdev; } key_def_t;

const key_def_t *key_find(const char *name);
int button_code(const char *name);   /* BTN_LEFT/RIGHT/MIDDLE yoki -1 */

typedef enum { IN_IDLE = 0, IN_CONNECTING, IN_READY, IN_FAILED } in_state_t;

typedef struct input_backend input_backend_t;

/* Backend yozadigan past darajadagi amallar. 0 = muvaffaqiyat. */
typedef struct {
    const char *name;
    int (*start)(void *impl, char *err, size_t errsz);
    int (*key)(void *impl, const key_def_t *k, bool down);
    int (*button)(void *impl, int code, bool down);
    int (*motion)(void *impl, double dx, double dy);
    int (*scroll)(void *impl, int steps);   /* steps > 0 = pastga */
    void (*close)(void *impl);
} input_ops_t;

#define IN_MAX_CAND 2
#define IN_MAX_KEYS 8

struct input_backend {
    const input_ops_t *cand_ops[IN_MAX_CAND];
    void *cand_impl[IN_MAX_CAND];
    int ncand;
    const input_ops_t *ops;      /* ishlayotgan backend (ulanishdan keyin) */
    void *impl;
    char name[32];
    atomic_int state;
    char error[256];
    pthread_mutex_t lock;
    pthread_t thread;
    bool thread_started;
    const char *keys_down[IN_MAX_KEYS];
    int nkeys;
    unsigned buttons_down;       /* bit: 0 chap, 1 o'ng, 2 o'rta */
};

/* cfg->input.backend bo'yicha yaratadi ("none" -> NULL). */
input_backend_t *input_create(const config_t *cfg);
void input_start_async(input_backend_t *b);
bool input_ready(input_backend_t *b);
in_state_t input_state(input_backend_t *b);

bool input_key_down(input_backend_t *b, const char *name);
bool input_key_up(input_backend_t *b, const char *name);
bool input_is_down(input_backend_t *b, const char *name);
bool input_combo(input_backend_t *b, const char *const *names, int n);
bool input_button(input_backend_t *b, const char *name, bool down);
bool input_click(input_backend_t *b, const char *name);
bool input_motion(input_backend_t *b, double dx, double dy);
bool input_scroll(input_backend_t *b, int steps);
void input_release_all(input_backend_t *b);
void input_destroy(input_backend_t *b);

/* Backendlarning o'zi (input_portal.c, input_uinput.c). */
extern const input_ops_t PORTAL_OPS;
extern const input_ops_t UINPUT_OPS;
void *portal_new(const char *token_file);
void *uinput_new(void);

#endif
