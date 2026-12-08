/* tracking.c — gestures/tracking.py ning C nusxasi. */
#include "tracking.h"

#include <stdio.h>
#include <string.h>

#include "geometry.h"

void tracker_init(hand_tracker_t *tr, const config_t *cfg, int max_hands, double lost_sec)
{
    memset(tr, 0, sizeof *tr);
    tr->cfg = cfg;
    tr->max_hands = max_hands < MAX_HANDS ? max_hands : MAX_HANDS;
    tr->lost_sec = lost_sec;
    tr->match_palms = 2.5;
    tr->next_id = 1;
}

static bool in_order(const hand_tracker_t *tr, int slot)
{
    for (int i = 0; i < tr->norder; i++)
        if (tr->order[i] == slot)
            return true;
    return false;
}

/* Yangi iz: ro'yxatda yo'q va shu kadrda band qilinmagan slotni oladi. */
static int new_track(hand_tracker_t *tr, const bool *reserved)
{
    int slot = -1;
    for (int s = 0; s < TRACK_SLOTS; s++)
        if (!in_order(tr, s) && !reserved[s]) {
            slot = s;
            break;
        }
    if (slot < 0)
        return -1;
    track_t *k = &tr->slots[slot];
    const config_t *c = tr->cfg;
    memset(k, 0, sizeof *k);
    k->id = tr->next_id++;
    k->palm = 100.0;
    for (int j = 0; j < NUM_LANDMARKS; j++) {
        pf_init(&k->filters[j], c->filter.min_cutoff, c->filter.beta, c->filter.d_cutoff);
        pf_init(&k->pose_filters[j], c->filter.pose_min_cutoff, c->filter.pose_beta, c->filter.d_cutoff);
    }
    analyzer_init(&k->analyzer, c);
    tr->order[tr->norder++] = slot;
    return slot;
}

typedef struct { double d; int di; int slot; } pair_t;

int tracker_update(hand_tracker_t *tr, const detection_t *dets, int ndet, double t, tracked_hand_t *out)
{
    /* 1) uzoq ko'rinmagan izlarni o'chirish (tartib saqlanadi) */
    int k = 0;
    for (int i = 0; i < tr->norder; i++)
        if (t - tr->slots[tr->order[i]].last_seen <= tr->lost_sec)
            tr->order[k++] = tr->order[i];
    tr->norder = k;

    int nd = ndet < tr->max_hands ? ndet : tr->max_hands;
    vec2_t centers[MAX_HANDS];
    double palms[MAX_HANDS];
    for (int di = 0; di < nd; di++) {
        centers[di] = g_palm_center(dets[di].p);
        palms[di] = g_palm_size(dets[di].p);
    }

    /* 2) eng yaqin juftlar (ochko'z usul, barqaror saralash) */
    pair_t pairs[MAX_HANDS * TRACK_SLOTS];
    int np = 0;
    for (int di = 0; di < nd; di++)
        for (int i = 0; i < tr->norder; i++) {
            track_t *trk = &tr->slots[tr->order[i]];
            double d = g_dist2(centers[di], trk->center);
            double lim = tr->match_palms * (palms[di] > trk->palm ? palms[di] : trk->palm);
            if (d <= lim)
                pairs[np++] = (pair_t){ d, di, tr->order[i] };
        }
    for (int i = 1; i < np; i++) {          /* insertion sort: teng masofalarda tartib saqlanadi */
        pair_t x = pairs[i];
        int j = i - 1;
        while (j >= 0 && pairs[j].d > x.d) {
            pairs[j + 1] = pairs[j];
            j--;
        }
        pairs[j + 1] = x;
    }
    int assigned[MAX_HANDS];
    bool reserved[TRACK_SLOTS] = { false };
    for (int di = 0; di < nd; di++)
        assigned[di] = -1;
    for (int i = 0; i < np; i++) {
        if (assigned[pairs[i].di] >= 0 || reserved[pairs[i].slot])
            continue;
        assigned[pairs[i].di] = pairs[i].slot;
        reserved[pairs[i].slot] = true;
    }

    /* 3) har bir qo'l: filtr -> tahlil */
    int nout = 0;
    for (int di = 0; di < nd; di++) {
        int slot = assigned[di];
        if (slot < 0) {
            if (tr->norder >= tr->max_hands) {
                /* eng uzoq ko'rinmagan izni almashtiramiz (barqaror saralash, so'ng birinchisini o'chirish) */
                for (int i = 1; i < tr->norder; i++) {
                    int x = tr->order[i], j = i - 1;
                    while (j >= 0 && tr->slots[tr->order[j]].last_seen > tr->slots[x].last_seen) {
                        tr->order[j + 1] = tr->order[j];
                        j--;
                    }
                    tr->order[j + 1] = x;
                }
                memmove(&tr->order[0], &tr->order[1], (size_t)(tr->norder - 1) * sizeof(int));
                tr->norder--;
            }
            slot = new_track(tr, reserved);
            if (slot < 0)
                continue;
            reserved[slot] = true;
        }
        track_t *trk = &tr->slots[slot];
        vec3_t smooth[NUM_LANDMARKS], fast[NUM_LANDMARKS];
        for (int j = 0; j < NUM_LANDMARKS; j++)
            smooth[j] = pf_filter(&trk->filters[j], dets[di].p[j], t);
        for (int j = 0; j < NUM_LANDMARKS; j++)
            fast[j] = pf_filter(&trk->pose_filters[j], dets[di].p[j], t);
        hand_features_t f = analyzer_analyze(&trk->analyzer, fast, smooth);
        trk->center = f.center;
        trk->palm = f.palm;
        trk->last_seen = t;
        snprintf(trk->handedness, sizeof trk->handedness, "%s", dets[di].handedness);

        tracked_hand_t *o = &out[nout++];
        o->id = trk->id;
        o->f = f;
        memcpy(o->lm, smooth, sizeof smooth);
        snprintf(o->handedness, sizeof o->handedness, "%s", dets[di].handedness);
    }
    return nout;
}
