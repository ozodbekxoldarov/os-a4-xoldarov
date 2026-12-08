/* geometry.c — gestures/geometry.py ning C nusxasi. */
#include "geometry.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const int FINGER_IDX[4][4] = { { 5, 6, 7, 8 }, { 9, 10, 11, 12 }, { 13, 14, 15, 16 }, { 17, 18, 19, 20 } };

/* Python'dagi math.degrees(x) = x / (pi/180): natija aynan bir xil bo'lishi uchun shunday hisoblaymiz. */
static double degrees(double rad)
{
    return rad / (M_PI / 180.0);
}

double g_dist3(vec3_t a, vec3_t b)
{
    double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return sqrt(dx * dx + dy * dy + dz * dz);
}

double g_dist2(vec2_t a, vec2_t b)
{
    return hypot(a.x - b.x, a.y - b.y);
}

double g_angle(vec3_t a, vec3_t b, vec3_t c)
{
    double v1[3] = { a.x - b.x, a.y - b.y, a.z - b.z };
    double v2[3] = { c.x - b.x, c.y - b.y, c.z - b.z };
    double n1 = sqrt(v1[0] * v1[0] + v1[1] * v1[1] + v1[2] * v1[2]);
    double n2 = sqrt(v2[0] * v2[0] + v2[1] * v2[1] + v2[2] * v2[2]);
    if (n1 < 1e-9 || n2 < 1e-9)
        return 180.0;
    double cosv = (v1[0] * v2[0] + v1[1] * v2[1] + v1[2] * v2[2]) / (n1 * n2);
    if (cosv > 1.0)
        cosv = 1.0;
    if (cosv < -1.0)
        cosv = -1.0;
    return degrees(acos(cosv));
}

double g_palm_size(const vec3_t *lm)
{
    double d = g_dist3(lm[WRIST], lm[MIDDLE_MCP]);
    return d > 1e-6 ? d : 1e-6;
}

vec2_t g_palm_center(const vec3_t *lm)
{
    static const int idx[4] = { 0, 5, 9, 17 };
    vec2_t c = { 0.0, 0.0 };
    for (int i = 0; i < 4; i++) {
        c.x += lm[idx[i]].x;
        c.y += lm[idx[i]].y;
    }
    c.x /= 4.0;
    c.y /= 4.0;
    return c;
}

double g_finger_bend(const vec3_t *lm, int finger)
{
    const int *f = FINGER_IDX[finger];
    return (g_angle(lm[f[0]], lm[f[1]], lm[f[2]]) + g_angle(lm[f[1]], lm[f[2]], lm[f[3]])) / 2.0;
}

double g_tip_reach(const vec3_t *lm, int finger)
{
    return g_dist3(lm[WRIST], lm[FINGER_IDX[finger][3]]) / g_palm_size(lm);
}

double g_thumb_bend(const vec3_t *lm)
{
    return (g_angle(lm[1], lm[2], lm[3]) + g_angle(lm[2], lm[3], lm[4])) / 2.0;
}

double g_thumb_out(const vec3_t *lm)
{
    return g_dist3(lm[THUMB_TIP], lm[PINKY_MCP]) / g_palm_size(lm);
}

double g_thumb_up_angle(const vec3_t *lm)
{
    double dx = lm[THUMB_TIP].x - lm[2].x;
    double dy = lm[THUMB_TIP].y - lm[2].y;
    double n = hypot(dx, dy);
    if (n < 1e-9)
        return 180.0;
    double c = -dy / n;
    if (c > 1.0)
        c = 1.0;
    if (c < -1.0)
        c = -1.0;
    return degrees(acos(c));
}

double g_pinch_dist(const vec3_t *lm, int tip)
{
    return g_dist3(lm[THUMB_TIP], lm[tip]) / g_palm_size(lm);
}

vec2_t g_midpoint(vec3_t a, vec3_t b)
{
    vec2_t m = { (a.x + b.x) / 2.0, (a.y + b.y) / 2.0 };
    return m;
}
