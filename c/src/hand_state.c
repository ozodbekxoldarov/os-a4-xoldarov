/* hand_state.c — gestures/hand_state.py ning C nusxasi. */
#include "hand_state.h"

#include "geometry.h"

const char *POSE_NAMES[POSE_COUNT] = {
    "unknown", "fist", "point", "cursor", "two", "three", "palm", "thumb_up", "shaka",
};

void schmitt_init(schmitt_t *s, double on, double off, bool low_on)
{
    s->on = on;
    s->off = off;
    s->low_on = low_on;
    s->state = false;
}

bool schmitt_update(schmitt_t *s, double v)
{
    if (s->low_on) {
        if (!s->state && v < s->on)
            s->state = true;
        else if (s->state && v > s->off)
            s->state = false;
    } else {
        if (!s->state && v > s->on)
            s->state = true;
        else if (s->state && v < s->off)
            s->state = false;
    }
    return s->state;
}

pose_t classify_pose(bool thumb, bool i, bool m, bool r, bool p, bool thumb_up)
{
    if (!i && !m && !r && !p)
        return (thumb && thumb_up) ? POSE_THUMB_UP : POSE_FIST;
    if (i && !m && !r && !p)
        return thumb ? POSE_CURSOR : POSE_POINT;
    if (i && m && !r && !p)
        return POSE_TWO;
    if (i && m && r && !p)
        return POSE_THREE;
    if (i && m && r && p)
        return POSE_PALM;
    if (!i && !m && !r && p && thumb)
        return POSE_SHAKA;
    return POSE_UNKNOWN;
}

void analyzer_init(hand_analyzer_t *a, const config_t *c)
{
    for (int k = 0; k < 4; k++) {
        schmitt_init(&a->bend[k], c->finger.bend_on, c->finger.bend_off, false);
        schmitt_init(&a->reach[k], c->finger.reach_on, c->finger.reach_off, false);
    }
    schmitt_init(&a->thumb_bend, c->thumb.bend_on, c->thumb.bend_off, false);
    schmitt_init(&a->thumb_out, c->thumb.out_on, c->thumb.out_off, false);
    schmitt_init(&a->pinch_i, c->pinch.on, c->pinch.off, true);
    schmitt_init(&a->pinch_m, c->pinch.on, c->pinch.off, true);
    a->thumb_up_max = c->thumb.up_max_angle;
    a->pinch_reach = c->pinch.min_index_reach;
}

hand_features_t analyzer_analyze(hand_analyzer_t *a, const vec3_t *lm, const vec3_t *motion)
{
    if (!motion)
        motion = lm;
    bool ext[4];
    for (int k = 0; k < 4; k++) {
        /* ikkala trigger ham har kadr yangilanishi shart (histerezis holati saqlanadi) */
        bool bent_ok = schmitt_update(&a->bend[k], g_finger_bend(lm, k));
        bool reach_ok = schmitt_update(&a->reach[k], g_tip_reach(lm, k));
        ext[k] = bent_ok && reach_ok;
    }
    bool tb = schmitt_update(&a->thumb_bend, g_thumb_bend(lm));
    bool to = schmitt_update(&a->thumb_out, g_thumb_out(lm));
    bool thumb = tb && to;
    bool thumb_up = thumb && g_thumb_up_angle(lm) <= a->thumb_up_max;

    double di = g_pinch_dist(lm, INDEX_TIP);
    double dm = g_pinch_dist(lm, MIDDLE_TIP);
    bool pi_raw = schmitt_update(&a->pinch_i, di);
    bool pm_raw = schmitt_update(&a->pinch_m, dm);
    /* mushtda bosh barmoq yig'ilgan ko'rsatkich uchiga tegadi: bu pinch emas */
    bool pi = pi_raw && g_tip_reach(lm, 0) > a->pinch_reach;
    /* o'ng klik: ko'rsatkich ochiq va o'rta barmoq uchi kaftdan uzoqda */
    bool pm = pm_raw && ext[0] && g_tip_reach(lm, 1) > a->pinch_reach && !pi;

    hand_features_t f;
    f.pose = classify_pose(thumb, ext[0], ext[1], ext[2], ext[3], thumb_up);
    f.palm = g_palm_size(motion);
    f.center = g_palm_center(motion);
    f.pinch_point = g_midpoint(motion[THUMB_TIP], motion[INDEX_TIP]);
    f.pinch_index = pi;
    f.pinch_middle = pm;
    f.pinch_index_dist = di;
    f.pinch_middle_dist = dm;
    f.fingers[0] = thumb;
    for (int k = 0; k < 4; k++)
        f.fingers[k + 1] = ext[k];
    f.thumb_up = thumb_up;
    return f;
}
