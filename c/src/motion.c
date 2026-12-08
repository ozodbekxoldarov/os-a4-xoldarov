/* motion.c — gestures/motion.py (SwipeDetector) ning C nusxasi. */
#include "motion.h"

#include <math.h>

const char *SWIPE_NAMES[5] = { "none", "left", "right", "up", "down" };

void swipe_init(swipe_t *s, double distance, double window, double cooldown, double dominance)
{
    s->distance = distance;
    s->window = window;
    s->cooldown = cooldown;
    s->dominance = dominance;
    s->blocked_until = -1e9;
    swipe_reset(s);
}

void swipe_reset(swipe_t *s)
{
    s->head = 0;
    s->count = 0;
}

static swipe_dir_t fire(swipe_t *s, double t, swipe_dir_t d)
{
    s->blocked_until = t + s->cooldown;
    swipe_reset(s);
    return d;
}

swipe_dir_t swipe_update(swipe_t *s, int has_pos, double x, double y, double t)
{
    if (!has_pos) {
        swipe_reset(s);
        return SWIPE_NONE;
    }
    /* oxiriga qo'shish (to'lib qolsa eng eskisini tashlaymiz) */
    int tail = (s->head + s->count) % SWIPE_BUF;
    s->t[tail] = t;
    s->x[tail] = x;
    s->y[tail] = y;
    if (s->count < SWIPE_BUF)
        s->count++;
    else
        s->head = (s->head + 1) % SWIPE_BUF;
    /* oynadan (window) eski nuqtalarni tashlash */
    while (s->count > 0 && t - s->t[s->head] > s->window) {
        s->head = (s->head + 1) % SWIPE_BUF;
        s->count--;
    }
    if (t < s->blocked_until || s->count < 3)
        return SWIPE_NONE;
    double dx = x - s->x[s->head], dy = y - s->y[s->head];
    double ax = fabs(dx), ay = fabs(dy);
    if (ax >= s->distance && ax >= s->dominance * ay)
        return fire(s, t, dx > 0 ? SWIPE_RIGHT : SWIPE_LEFT);
    if (ay >= s->distance && ay >= s->dominance * ax)
        return fire(s, t, dy > 0 ? SWIPE_DOWN : SWIPE_UP);
    return SWIPE_NONE;
}
