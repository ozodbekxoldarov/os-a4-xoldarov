/*
 * hand_state.h — bitta qo'lning holati: barmoqlar, pinch, poza. Histerezisli triggerlar
 * (Schmitt) bilan: qiymat chegara atrofida tebransa ham holat miltillamaydi.
 */
#ifndef JARVIS_HAND_STATE_H
#define JARVIS_HAND_STATE_H

#include <stdbool.h>

#include "common.h"
#include "config.h"

typedef enum {
    POSE_NONE = -1,
    POSE_UNKNOWN = 0,
    POSE_FIST,
    POSE_POINT,      /* ☝️ */
    POSE_CURSOR,     /* L: bosh barmoq + ko'rsatkich */
    POSE_TWO,        /* ✌️ */
    POSE_THREE,
    POSE_PALM,       /* ✋ */
    POSE_THUMB_UP,   /* 👍 */
    POSE_SHAKA,      /* 🤙 */
    POSE_COUNT
} pose_t;

extern const char *POSE_NAMES[POSE_COUNT];

typedef struct {
    double on, off;
    bool low_on;   /* true: qiymat kichik bo'lsa yoqiladi (masofa kabi) */
    bool state;
} schmitt_t;

void schmitt_init(schmitt_t *s, double on, double off, bool low_on);
bool schmitt_update(schmitt_t *s, double value);

typedef struct {
    pose_t pose;
    double palm;              /* kaft o'lchami (piksel) */
    vec2_t center;            /* kaft markazi */
    vec2_t pinch_point;       /* bosh barmoq va ko'rsatkich uchlari o'rtasi */
    bool pinch_index, pinch_middle;
    double pinch_index_dist, pinch_middle_dist;
    bool fingers[5];          /* bosh, ko'rsatkich, o'rta, nomsiz, jimjiloq */
    bool thumb_up;
} hand_features_t;

typedef struct {
    schmitt_t bend[4], reach[4];
    schmitt_t thumb_bend, thumb_out;
    schmitt_t pinch_i, pinch_m;
    double thumb_up_max, pinch_reach;
} hand_analyzer_t;

pose_t classify_pose(bool thumb, bool index, bool middle, bool ring, bool pinky, bool thumb_up);
void analyzer_init(hand_analyzer_t *a, const config_t *cfg);

/* lm: poza uchun (tez filtr), motion: harakat uchun (silliq filtr). */
hand_features_t analyzer_analyze(hand_analyzer_t *a, const vec3_t *lm, const vec3_t *motion);

#endif
