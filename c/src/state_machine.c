/* state_machine.c — gestures/state_machine.py ning C nusxasi (mantiq aynan bir xil). */
#include "state_machine.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "geometry.h"

const char *MODE_NAMES[MODE_COUNT] = { "SLEEP", "IDLE", "CURSOR", "SCROLL", "SWIPE", "VOLUME", "ZOOM", "SWITCH" };
const char *TWO_NAMES[3] = { "both_pinch", "both_palms", "both_fists" };

#define ACT(c, fn, ...) ((c)->act->fn((c)->act_ctx, __VA_ARGS__))
#define ACT0(c, fn) ((c)->act->fn((c)->act_ctx))

/* ---------------- ushlab turish o'lchagichi ---------------- */

static void hold_update(hold_t *h, int value, double t)
{
    if (value != h->value) {
        h->value = value;
        h->since = t;
        h->fired = false;
    }
}

static double hold_held(const hold_t *h, double t)
{
    return t - h->since;
}

static bool hold_try_fire(hold_t *h, int value, double hold, double t)
{
    if (h->value == value && !h->fired && t - h->since >= hold) {
        h->fired = true;
        return true;
    }
    return false;
}

/* ---------------- poza <-> rejim ---------------- */

static jmode_t pose_mode(int pose)
{
    switch (pose) {
    case POSE_POINT: return MODE_VOLUME;
    case POSE_TWO: return MODE_SCROLL;
    case POSE_THREE: return MODE_SWIPE;
    case POSE_CURSOR: return MODE_CURSOR;
    case POSE_PALM: return MODE_SWITCH;
    default: return MODE_NONE;
    }
}

static int mode_pose(jmode_t m)
{
    switch (m) {
    case MODE_VOLUME: return POSE_POINT;
    case MODE_SCROLL: return POSE_TWO;
    case MODE_SWIPE: return POSE_THREE;
    case MODE_CURSOR: return POSE_CURSOR;
    case MODE_SWITCH: return POSE_PALM;
    default: return POSE_NONE;
    }
}

static bool one_hand_mode(jmode_t m)
{
    return m == MODE_CURSOR || m == MODE_SCROLL || m == MODE_SWIPE || m == MODE_VOLUME || m == MODE_SWITCH;
}

static bool moving_mode(jmode_t m)
{
    return m == MODE_SWIPE || m == MODE_SWITCH;
}

static bool mode_enabled(const controller_t *c, jmode_t m)
{
    if (m == MODE_CURSOR)
        return c->cfg->cursor.enabled;
    if (m == MODE_SWIPE)
        return c->cfg->swipe.enabled;
    if (m == MODE_SWITCH)
        return c->cfg->sw.enabled;
    return true;
}

static void logf_(controller_t *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#include <stdarg.h>
static void logf_(controller_t *c, const char *fmt, ...)
{
    if (!c->log)
        return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    c->log(buf);
}

/* ---------------- rejim almashtirish ---------------- */

static void init_mode(controller_t *c, jmode_t mode, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    const config_t *cf = c->cfg;
    vec2_t ctr = f->center;
    switch (mode) {
    case MODE_VOLUME:
        st->prev_y = ctr.y;
        st->acc = 0.0;
        break;
    case MODE_SCROLL:
        st->prev_y = ctr.y;
        st->prev_t = t;
        st->acc = 0.0;
        break;
    case MODE_SWIPE:
        st->palm = f->palm;
        swipe_init(&st->det, cf->swipe.distance, cf->swipe.window, cf->swipe.cooldown, cf->swipe.dominance);
        break;
    case MODE_SWITCH:
        st->palm = f->palm;
        st->ax = ctr.x / f->palm;
        st->ay = ctr.y / f->palm;
        st->alt = false;
        st->vdone = false;
        st->v_block = 0.0;
        break;
    case MODE_CURSOR:
        /* rejimga kirishda pinch allaqachon bo'lsa, u qo'yib yuborilmaguncha klik hisoblanmaydi */
        st->prev = ctr;
        st->prev_t = t;
        st->pi_prev = f->pinch_index;
        st->pm_prev = f->pinch_middle;
        st->has_pi_since = st->has_pm_since = false;
        st->dragging = false;
        st->freeze_until = 0.0;
        break;
    default:
        break;
    }
}

static void set_mode(controller_t *c, jmode_t mode, double t, const tracked_hand_t *hand, const char *reason)
{
    jmode_t old = c->mode;
    if (old == mode)
        return;
    if (old == MODE_CURSOR && c->ms.dragging)
        ACT(c, button, "left", false);
    if (old == MODE_SWITCH && c->ms.alt)
        ACT0(c, window_release);             /* Alt qo'yib yuboriladi -> tanlangan oyna ochiladi */
    c->mode = mode;
    c->primary_id = hand ? hand->id : 0;
    c->exit_pending = false;
    memset(&c->ms, 0, sizeof c->ms);
    if (hand)
        init_mode(c, mode, &hand->f, t);
    if (reason && *reason)
        logf_(c, "Rejim: %s -> %s (%s)", MODE_NAMES[old], MODE_NAMES[mode], reason);
    else
        logf_(c, "Rejim: %s -> %s", MODE_NAMES[old], MODE_NAMES[mode]);
}

/* ---------------- yordamchilar ---------------- */

/* Kaft o'lchami bo'yicha eng katta ikki qo'l (teng bo'lsa asl tartib saqlanadi). */
static void pair(const tracked_hand_t *hands, int n, const tracked_hand_t **a, const tracked_hand_t **b)
{
    (void)n;
    if (hands[1].f.palm > hands[0].f.palm) {
        *a = &hands[1];
        *b = &hands[0];
    } else {
        *a = &hands[0];
        *b = &hands[1];
    }
}

static int two_hand_pose(const tracked_hand_t *hands, int n)
{
    if (n < 2)
        return TWO_NONE;
    const tracked_hand_t *a, *b;
    pair(hands, n, &a, &b);
    if (a->f.pinch_index && b->f.pinch_index)
        return TWO_PINCH;
    if (a->f.pose == POSE_PALM && b->f.pose == POSE_PALM)
        return TWO_PALMS;
    if (a->f.pose == POSE_FIST && b->f.pose == POSE_FIST)
        return TWO_FISTS;
    return TWO_NONE;
}

static const tracked_hand_t *pick_primary(const controller_t *c, const tracked_hand_t *hands, int n)
{
    if (c->primary_id != 0)
        for (int i = 0; i < n; i++)
            if (hands[i].id == c->primary_id)
                return &hands[i];
    const tracked_hand_t *best = NULL;
    for (int i = 0; i < n; i++) {          /* faol pozali qo'llar ichidan eng kattasi */
        if (hands[i].f.pose == POSE_FIST || hands[i].f.pose == POSE_UNKNOWN)
            continue;
        if (!best || hands[i].f.palm > best->f.palm)
            best = &hands[i];
    }
    if (best)
        return best;
    for (int i = 0; i < n; i++)
        if (!best || hands[i].f.palm > best->f.palm)
            best = &hands[i];
    return best;
}

static void track_only(controller_t *c, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    if (c->mode == MODE_VOLUME || c->mode == MODE_SCROLL)
        st->prev_y = f->center.y;
    if (c->mode == MODE_SCROLL || c->mode == MODE_CURSOR)
        st->prev_t = t;
    if (c->mode == MODE_CURSOR)
        st->prev = f->center;
}

/* ---------------- rejimlar ---------------- */

static void do_volume(controller_t *c, const hand_features_t *f)
{
    mode_state_t *st = &c->ms;
    double step = c->cfg->volume.step;
    double y = f->center.y;
    st->acc += (y - st->prev_y) / f->palm;
    st->prev_y = y;
    int n = (int)(st->acc / step);
    if (n) {
        st->acc -= n * step;
        ACT(c, volume, -n);                 /* qo'l yuqoriga (y kamayadi) -> ovoz + */
    }
}

static void do_scroll(controller_t *c, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    const config_t *cf = c->cfg;
    double y = f->center.y;
    double dt = t - st->prev_t;
    double dy = (y - st->prev_y) / f->palm;
    st->prev_y = y;
    st->prev_t = t;
    if (dt <= 0)
        return;
    double v = dy / dt;                     /* kaft/soniya, + = pastga */
    if (fabs(v) < cf->scroll.deadzone)
        return;
    double amount = dy * cf->scroll.gain * (1.0 + cf->scroll.accel * fabs(v));
    if (cf->scroll.natural)
        amount = -amount;
    double lim = cf->scroll.max_per_frame;
    double a = st->acc + amount;
    st->acc = a > lim ? lim : (a < -lim ? -lim : a);
    int n = (int)st->acc;
    if (n) {
        st->acc -= n;
        ACT(c, scroll, n);
    }
}

static void do_swipe(controller_t *c, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    swipe_dir_t d = swipe_update(&st->det, 1, f->center.x / st->palm, f->center.y / st->palm, t);
    if (d != SWIPE_NONE)
        ACT(c, swipe, SWIPE_NAMES[d]);
}

static void do_switch(controller_t *c, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    const config_t *cf = c->cfg;
    double palm = st->palm;
    double x = f->center.x / palm, y = f->center.y / palm;
    double dx = x - st->ax, dy = y - st->ay;

    if (!st->alt) {
        if (t >= st->v_block && fabs(dy) >= cf->sw.vertical && fabs(dy) >= 1.5 * fabs(dx)) {
            st->vdone = true;
            st->ax = x;
            st->ay = y;
            st->v_block = t + cf->sw.vertical_cooldown;
            ACT(c, overview, dy < 0);        /* yuqoriga -> ochish, pastga -> yopish */
            return;
        }
        if (st->vdone) {
            st->ax = x;
            return;
        }
    }
    double step = cf->sw.step;
    while (dx >= step) {
        ACT(c, window_step, true);
        st->alt = true;
        st->ax += step;
        dx -= step;
    }
    while (dx <= -step) {
        ACT(c, window_step, false);
        st->alt = true;
        st->ax -= step;
        dx += step;
    }
    if (st->alt)
        st->ay = f->center.y / palm;
}

static void do_cursor(controller_t *c, const hand_features_t *f, double t)
{
    mode_state_t *st = &c->ms;
    const config_t *cf = c->cfg;
    bool pi = f->pinch_index, pm = f->pinch_middle;

    /* chap klik / drag */
    if (pi && !st->pi_prev) {
        st->has_pi_since = true;
        st->pi_since = t;
        st->freeze_until = t + cf->cursor.freeze_sec;
    }
    if (pi && st->has_pi_since && !st->dragging && t - st->pi_since >= cf->cursor.drag_hold) {
        ACT(c, button, "left", true);
        st->dragging = true;
    }
    if (!pi && st->pi_prev) {
        if (st->dragging) {
            ACT(c, button, "left", false);
            st->dragging = false;
        } else if (st->has_pi_since) {
            ACT(c, click, "left");
        }
        st->has_pi_since = false;
        st->freeze_until = t + cf->cursor.freeze_sec;
    }
    /* o'ng klik */
    if (pm && !st->pm_prev) {
        st->has_pm_since = true;
        st->pm_since = t;
        st->freeze_until = t + cf->cursor.freeze_sec;
    }
    if (!pm && st->pm_prev) {
        if (st->has_pm_since && t - st->pm_since <= cf->cursor.right_click_max)
            ACT(c, click, "right");
        st->has_pm_since = false;
        st->freeze_until = t + cf->cursor.freeze_sec;
    }
    st->pi_prev = pi;
    st->pm_prev = pm;

    /* harakat (touchpad uslubida, nisbiy) */
    vec2_t ctr = f->center, prev = st->prev;
    double dt = t - st->prev_t;
    st->prev = ctr;
    st->prev_t = t;
    if (dt <= 0 || (t < st->freeze_until && !st->dragging))
        return;
    double dx = (ctr.x - prev.x) / f->palm, dy = (ctr.y - prev.y) / f->palm;
    double d = hypot(dx, dy);
    if (d < cf->cursor.deadzone)
        return;
    double gain = cf->cursor.speed * (1.0 + cf->cursor.accel * d / dt);
    ACT(c, pointer_move, dx * gain, dy * gain);
}

static double zoom_dist(const tracked_hand_t *a, const tracked_hand_t *b)
{
    double palm = (a->f.palm + b->f.palm) / 2.0;
    return g_dist2(a->f.pinch_point, b->f.pinch_point) / palm;
}

static void do_zoom(controller_t *c, const tracked_hand_t *hands, int n)
{
    mode_state_t *st = &c->ms;
    const tracked_hand_t *a, *b;
    pair(hands, n, &a, &b);
    double d = zoom_dist(a, b);
    if (d <= 1e-6 || st->zprev <= 1e-6) {
        st->zprev = d;
        return;
    }
    st->zacc += log(d / st->zprev);
    st->zprev = d;
    double step = c->cfg->zoom.step;
    int k = (int)(st->zacc / step);
    if (k) {
        st->zacc -= k * step;
        ACT(c, zoom, k);                    /* + = qo'llar uzoqlashdi = kattalashtirish */
    }
}

static void run_mode(controller_t *c, const hand_features_t *f, double t)
{
    switch (c->mode) {
    case MODE_VOLUME: do_volume(c, f); break;
    case MODE_SCROLL: do_scroll(c, f, t); break;
    case MODE_SWIPE: do_swipe(c, f, t); break;
    case MODE_CURSOR: do_cursor(c, f, t); break;
    case MODE_SWITCH: do_switch(c, f, t); break;
    default: break;
    }
}

/* ---------------- asosiy sikl ---------------- */

void controller_init(controller_t *c, const config_t *cfg, const actions_if_t *act, void *act_ctx,
                     void (*log)(const char *msg))
{
    memset(c, 0, sizeof *c);
    c->cfg = cfg;
    c->act = act;
    c->act_ctx = act_ctx;
    c->log = log;
    c->mode = MODE_IDLE;
    c->last_pose = POSE_NONE;
    c->last_two = TWO_NONE;
    c->pose.value = POSE_NONE;
    c->two.value = TWO_NONE;
    c->last_static = c->last_two_static = -1e9;
}

void controller_update(controller_t *c, const tracked_hand_t *hands, int n, double t)
{
    const config_t *cf = c->cfg;
    if (n == 0) {
        hold_update(&c->pose, POSE_NONE, t);
        hold_update(&c->two, TWO_NONE, t);
        c->last_pose = POSE_NONE;
        c->last_two = TWO_NONE;
        if (c->present && c->has_seen && t - c->last_seen >= cf->timing.lost_sec) {
            c->present = false;
            if (c->mode != MODE_IDLE && c->mode != MODE_SLEEP)
                set_mode(c, MODE_IDLE, t, NULL, "qo'l ko'rinmay qoldi");
            ACT0(c, release_all);
        }
        return;
    }
    c->last_seen = t;
    c->has_seen = true;
    c->present = true;

    int two = two_hand_pose(hands, n);
    hold_update(&c->two, two, t);
    c->last_two = two;

    /* --- uxlash / uyg'onish */
    if (c->mode == MODE_SLEEP) {
        if (hold_try_fire(&c->two, TWO_PALMS, cf->timing.sleep_hold, t)) {
            set_mode(c, MODE_IDLE, t, NULL, "uyg'ondi");
            ACT(c, notify, "Jarvis uyg'ondi");
        }
        return;
    }
    if (hold_try_fire(&c->two, TWO_PALMS, cf->timing.sleep_hold, t)) {
        set_mode(c, MODE_SLEEP, t, NULL, "uxlash");
        ACT0(c, release_all);
        ACT(c, notify, "Jarvis uxlash rejimida. Uyg'otish: 2 ta ochiq kaft");
        return;
    }

    /* --- 2 qo'lli zoom */
    if (c->mode == MODE_ZOOM) {
        if (two == TWO_PINCH) {
            c->exit_pending = false;
            do_zoom(c, hands, n);
        } else {
            if (!c->exit_pending) {
                c->exit_pending = true;
                c->exit_since = t;
            }
            if (t - c->exit_since >= cf->timing.exit_sec)
                set_mode(c, MODE_IDLE, t, NULL, "pinch tugadi");
        }
        return;
    }
    if (two == TWO_PINCH && hold_held(&c->two, t) >= cf->timing.zoom_enter) {
        set_mode(c, MODE_ZOOM, t, NULL, "2 qo'lda pinch");
        const tracked_hand_t *a, *b;
        pair(hands, n, &a, &b);
        c->ms.zprev = zoom_dist(a, b);
        c->ms.zacc = 0.0;
        return;
    }

    /* --- 2 qo'lli statik: mute */
    if (two == TWO_FISTS && t - c->last_two_static >= cf->timing.static_cooldown
        && hold_try_fire(&c->two, TWO_FISTS, cf->timing.mute_hold, t)) {
        c->last_two_static = t;
        ACT0(c, mute_toggle);
    }

    /* --- bir qo'lli */
    const tracked_hand_t *primary = pick_primary(c, hands, n);
    const hand_features_t *f = &primary->f;
    int pose = f->pose;
    hold_update(&c->pose, pose, t);
    c->last_pose = pose;

    if (one_hand_mode(c->mode)) {
        if (primary->id != c->primary_id) {
            set_mode(c, MODE_IDLE, t, NULL, "boshqa qo'l");
        } else {
            bool busy = c->mode == MODE_CURSOR && (f->pinch_index || f->pinch_middle || c->ms.dragging);
            if (pose == POSE_FIST && !busy) {
                set_mode(c, MODE_IDLE, t, NULL, "musht");
                return;
            }
            if (pose == mode_pose(c->mode) || busy) {
                c->exit_pending = false;
                run_mode(c, f, t);
                return;
            }
            if (!c->exit_pending) {
                c->exit_pending = true;
                c->exit_since = t;
            }
            /* boshqa rejimning aniq pozasi barqaror turibdi -> darhol o'tamiz */
            jmode_t nxt = pose_mode(pose);
            if (nxt != MODE_NONE && nxt != c->mode && !moving_mode(c->mode) && mode_enabled(c, nxt)
                && hold_held(&c->pose, t) >= cf->timing.enter_sec) {
                char reason[64];
                snprintf(reason, sizeof reason, "%s, tez o'tish", POSE_NAMES[pose]);
                set_mode(c, nxt, t, primary, reason);
                return;
            }
            if (t - c->exit_since < cf->timing.exit_sec) {
                if (moving_mode(c->mode))
                    run_mode(c, f, t);           /* harakatda poza miltillashi mumkin */
                else
                    track_only(c, f, t);
                return;
            }
            set_mode(c, MODE_IDLE, t, NULL, "ishora o'zgardi");
        }
    }

    if (two != TWO_NONE)                         /* 2 qo'lli ishora shakllanmoqda */
        return;
    jmode_t target = pose_mode(pose);
    if (target != MODE_NONE && !mode_enabled(c, target))
        target = MODE_NONE;
    if (target != MODE_NONE) {
        double need = target == MODE_SWITCH ? cf->sw.enter_sec : cf->timing.enter_sec;
        if (hold_held(&c->pose, t) >= need)
            set_mode(c, target, t, primary, POSE_NAMES[pose]);
        return;
    }
    if ((pose == POSE_THUMB_UP || pose == POSE_SHAKA) && !c->pose.fired
        && hold_held(&c->pose, t) >= cf->timing.static_hold && t - c->last_static >= cf->timing.static_cooldown) {
        c->pose.fired = true;
        c->last_static = t;
        if (pose == POSE_THUMB_UP)
            ACT0(c, play_pause);
        else
            ACT0(c, open_telegram);
    }
}
