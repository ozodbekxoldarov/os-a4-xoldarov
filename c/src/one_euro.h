/*
 * one_euro.h — 1€ (One Euro) filtr: titrashni yo'qotadi, tez harakatda kechikmaydi.
 * Casiez, Roussel, Vogel, "1€ Filter", CHI 2012.
 */
#ifndef JARVIS_ONE_EURO_H
#define JARVIS_ONE_EURO_H

#include <stdbool.h>

#include "common.h"

typedef struct {
    double min_cutoff, beta, d_cutoff;
    double x, dx, t;
    bool has;
} one_euro_t;

typedef struct { one_euro_t f[3]; } point_filter_t;   /* x, y, z uchun */

void oe_init(one_euro_t *f, double min_cutoff, double beta, double d_cutoff);
void oe_reset(one_euro_t *f);
double oe_filter(one_euro_t *f, double x, double t);

void pf_init(point_filter_t *p, double min_cutoff, double beta, double d_cutoff);
vec3_t pf_filter(point_filter_t *p, vec3_t v, double t);

#endif
