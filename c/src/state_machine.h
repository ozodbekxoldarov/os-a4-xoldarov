/*
 * state_machine.h — ishoralar holat mashinasi: bir vaqtda faqat bitta rejim faol.
 *
 *   SLEEP  - uxlash: faqat "2 ta ochiq kaft" tinglanadi
 *   IDLE   - tayyor
 *   VOLUME - ☝️ yuqoriga/pastga -> ovoz
 *   SCROLL - ✌️ tezlikka proporsional skroll
 *   SWIPE  - 3 barmoq siltash
 *   CURSOR - L shakl: kursor, pinch = klik/drag
 *   ZOOM   - 2 qo'lda pinch
 *   SWITCH - ✋ kaft: oyna tanlash (Alt+Tab), yuqoriga = barcha oynalar
 *
 * Amallar abstrakt interfeys (actions_if_t) orqali chaqiriladi: real tizim amallari yoki testdagi
 * yozib boruvchi soxta amallar ulanishi mumkin.
 */
#ifndef JARVIS_STATE_MACHINE_H
#define JARVIS_STATE_MACHINE_H

#include <stdbool.h>

#include "config.h"
#include "motion.h"
#include "tracking.h"

typedef enum {
    MODE_NONE = -1,
    MODE_SLEEP = 0, MODE_IDLE, MODE_CURSOR, MODE_SCROLL, MODE_SWIPE, MODE_VOLUME, MODE_ZOOM, MODE_SWITCH,
    MODE_COUNT
} jmode_t;

extern const char *MODE_NAMES[MODE_COUNT];

typedef enum { TWO_NONE = -1, TWO_PINCH = 0, TWO_PALMS, TWO_FISTS } two_t;

extern const char *TWO_NAMES[3];

/* Holat mashinasi chaqiradigan amallar (Python'dagi SystemActions metodlari bilan bir xil). */
typedef struct {
    void (*volume)(void *ctx, int steps);
    void (*scroll)(void *ctx, int steps);
    void (*swipe)(void *ctx, const char *direction);
    void (*pointer_move)(void *ctx, double dx, double dy);
    void (*button)(void *ctx, const char *name, bool down);
    void (*click)(void *ctx, const char *name);
    void (*zoom)(void *ctx, int steps);
    void (*mute_toggle)(void *ctx);
    void (*play_pause)(void *ctx);
    void (*open_telegram)(void *ctx);
    void (*release_all)(void *ctx);
    void (*notify)(void *ctx, const char *text);
    void (*overview)(void *ctx, bool open);
    void (*window_step)(void *ctx, bool forward);
    void (*window_release)(void *ctx);
} actions_if_t;

typedef struct { int value; double since; bool fired; } hold_t;

/* Faol rejimning ichki holati. */
typedef struct {
    double prev_y, prev_t, acc;          /* VOLUME, SCROLL */
    double palm;                          /* SWIPE, SWITCH */
    swipe_t det;                          /* SWIPE */
    vec2_t prev;                          /* CURSOR */
    bool pi_prev, pm_prev, has_pi_since, has_pm_since, dragging;
    double pi_since, pm_since, freeze_until;
    double ax, ay, v_block;               /* SWITCH */
    bool alt, vdone;
    double zprev, zacc;                   /* ZOOM */
} mode_state_t;

typedef struct {
    const config_t *cfg;
    const actions_if_t *act;
    void *act_ctx;
    void (*log)(const char *msg);

    jmode_t mode;
    int primary_id;                       /* 0 = yo'q */
    int last_pose;                        /* pose_t yoki -1 */
    int last_two;                         /* two_t */
    hold_t pose, two;
    bool has_seen, present;
    double last_seen;
    bool exit_pending;
    double exit_since;
    double last_static, last_two_static;
    mode_state_t ms;
} controller_t;

void controller_init(controller_t *c, const config_t *cfg, const actions_if_t *act, void *act_ctx,
                     void (*log)(const char *msg));
void controller_update(controller_t *c, const tracked_hand_t *hands, int n, double t);

#endif
