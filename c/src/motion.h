/* motion.h — siltash (swipe) aniqlash: tez harakatni 4 yo'nalishda topadi. */
#ifndef JARVIS_MOTION_H
#define JARVIS_MOTION_H

#define SWIPE_BUF 256

typedef enum { SWIPE_NONE = 0, SWIPE_LEFT, SWIPE_RIGHT, SWIPE_UP, SWIPE_DOWN } swipe_dir_t;

extern const char *SWIPE_NAMES[5];

typedef struct {
    double distance, window, cooldown, dominance;
    double t[SWIPE_BUF], x[SWIPE_BUF], y[SWIPE_BUF];   /* halqa bufer (ring buffer) */
    int head, count;
    double blocked_until;
} swipe_t;

void swipe_init(swipe_t *s, double distance, double window, double cooldown, double dominance);
void swipe_reset(swipe_t *s);
/* has_pos=0 bo'lsa (qo'l yo'q) tarix tozalanadi. */
swipe_dir_t swipe_update(swipe_t *s, int has_pos, double x, double y, double t);

#endif
