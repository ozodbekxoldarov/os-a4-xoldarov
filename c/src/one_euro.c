/* one_euro.c — 1€ filtr (filters/one_euro.py ning C nusxasi). */
#include "one_euro.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Past chastotali filtr koeffitsienti: kesish chastotasi va vaqt qadami bo'yicha. */
static double alpha(double cutoff, double dt)
{
    double tau = 1.0 / (2.0 * M_PI * cutoff);
    return 1.0 / (1.0 + tau / dt);
}

void oe_init(one_euro_t *f, double min_cutoff, double beta, double d_cutoff)
{
    f->min_cutoff = min_cutoff;
    f->beta = beta;
    f->d_cutoff = d_cutoff;
    oe_reset(f);
}

void oe_reset(one_euro_t *f)
{
    f->has = false;
    f->x = f->dx = f->t = 0.0;
}

double oe_filter(one_euro_t *f, double x, double t)
{
    if (!f->has) {
        f->x = x;
        f->t = t;
        f->dx = 0.0;
        f->has = true;
        return x;
    }
    double dt = t - f->t;
    if (dt <= 0)
        return f->x;
    double a_d = alpha(f->d_cutoff, dt);
    double dx = (x - f->x) / dt;                      /* tezlik */
    f->dx = a_d * dx + (1.0 - a_d) * f->dx;
    double cutoff = f->min_cutoff + f->beta * fabs(f->dx);   /* tez harakat -> kamroq silliqlash */
    double a = alpha(cutoff, dt);
    f->x = a * x + (1.0 - a) * f->x;
    f->t = t;
    return f->x;
}

void pf_init(point_filter_t *p, double min_cutoff, double beta, double d_cutoff)
{
    for (int i = 0; i < 3; i++)
        oe_init(&p->f[i], min_cutoff, beta, d_cutoff);
}

vec3_t pf_filter(point_filter_t *p, vec3_t v, double t)
{
    vec3_t r = { oe_filter(&p->f[0], v.x, t), oe_filter(&p->f[1], v.y, t), oe_filter(&p->f[2], v.z, t) };
    return r;
}
