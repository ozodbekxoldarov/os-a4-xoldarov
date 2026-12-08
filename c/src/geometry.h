/*
 * geometry.h — qo'l geometriyasi. Barcha masofalar kaft o'lchamiga (bilak -> o'rta barmoq asosi,
 * 0 -> 9) bo'linadi, shuning uchun qo'l kameradan uzoq yoki yaqin bo'lsa ham natija bir xil.
 */
#ifndef JARVIS_GEOMETRY_H
#define JARVIS_GEOMETRY_H

#include "common.h"

enum { WRIST = 0, THUMB_TIP = 4, INDEX_MCP = 5, INDEX_TIP = 8, MIDDLE_MCP = 9, MIDDLE_TIP = 12, PINKY_MCP = 17 };

/* Barmoqlar: MCP, PIP, DIP, TIP indekslari. */
extern const int FINGER_IDX[4][4];   /* 0 ko'rsatkich, 1 o'rta, 2 nomsiz, 3 jimjiloq */

double g_dist3(vec3_t a, vec3_t b);
double g_dist2(vec2_t a, vec2_t b);
double g_angle(vec3_t a, vec3_t b, vec3_t c);          /* b dagi burchak, gradus (180 = to'g'ri) */
double g_palm_size(const vec3_t *lm);
vec2_t g_palm_center(const vec3_t *lm);
double g_finger_bend(const vec3_t *lm, int finger);     /* PIP va DIP burchaklari o'rtachasi */
double g_tip_reach(const vec3_t *lm, int finger);       /* uchining bilakdan masofasi / kaft */
double g_thumb_bend(const vec3_t *lm);
double g_thumb_out(const vec3_t *lm);                   /* bosh barmoq uchi -> jimjiloq asosi / kaft */
double g_thumb_up_angle(const vec3_t *lm);              /* 0 = tik yuqoriga */
double g_pinch_dist(const vec3_t *lm, int tip);         /* bosh barmoq uchi -> tip / kaft */
vec2_t g_midpoint(vec3_t a, vec3_t b);

#endif
