/*
 * tracking.h — qo'llarni kadrdan kadrga kuzatish: har bir qo'lga doimiy id, alohida filtrlar
 * va histerezis holati. MediaPipe qo'llarni har kadrda har xil tartibda berishi mumkin.
 */
#ifndef JARVIS_TRACKING_H
#define JARVIS_TRACKING_H

#include "common.h"
#include "config.h"
#include "hand_state.h"
#include "one_euro.h"

typedef struct {
    int id;
    hand_features_t f;
    vec3_t lm[NUM_LANDMARKS];     /* silliq filtrlangan nuqtalar */
    char handedness[16];
} tracked_hand_t;

#define TRACK_SLOTS (MAX_HANDS * 2)

typedef struct {
    int id;
    point_filter_t filters[NUM_LANDMARKS];        /* harakat uchun (silliq) */
    point_filter_t pose_filters[NUM_LANDMARKS];   /* poza uchun (tez) */
    hand_analyzer_t analyzer;
    vec2_t center;
    double palm, last_seen;
    char handedness[16];
} track_t;

typedef struct {
    const config_t *cfg;
    int max_hands;
    double lost_sec, match_palms;
    track_t slots[TRACK_SLOTS];
    int order[TRACK_SLOTS];   /* faol izlar ro'yxati (slot indekslari), Python'dagi list tartibi */
    int norder;
    int next_id;
} hand_tracker_t;

void tracker_init(hand_tracker_t *tr, const config_t *cfg, int max_hands, double lost_sec);

/* Shu kadrda ko'ringan qo'llarni out[] ga yozadi va sonini qaytaradi. */
int tracker_update(hand_tracker_t *tr, const detection_t *dets, int ndet, double t, tracked_hand_t *out);

#endif
