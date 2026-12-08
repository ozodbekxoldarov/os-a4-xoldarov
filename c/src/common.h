/*
 * common.h — umumiy turlar va yordamchi funksiyalar.
 *
 * Qo'l nuqtalari piksel koordinatalarida (x, y, z): MediaPipe 21 ta nuqta beradi.
 *   0 bilak | 1-4 bosh barmoq | 5-8 ko'rsatkich | 9-12 o'rta | 13-16 nomsiz | 17-20 jimjiloq
 */
#ifndef JARVIS_COMMON_H
#define JARVIS_COMMON_H

#include <stdbool.h>
#include <stddef.h>

#define NUM_LANDMARKS 21
#define MAX_HANDS 2

typedef struct { double x, y, z; } vec3_t;
typedef struct { double x, y; } vec2_t;

/* Bitta aniqlangan qo'l (MediaPipe natijasi). */
typedef struct {
    vec3_t p[NUM_LANDMARKS];
    char handedness[16];
} detection_t;

/* Bitta kadr: vaqt (CLOCK_MONOTONIC, soniya) va qo'llar. */
typedef struct {
    double t;
    int n;
    detection_t hands[MAX_HANDS];
} frame_t;

/* CLOCK_MONOTONIC bo'yicha hozirgi vaqt (soniya). Python'dagi time.perf_counter() bilan bir xil soat. */
double now_monotonic(void);

/* "HH:MM:SS xabar" ko'rinishida stderr'ga yozadi (oqimlar uchun xavfsiz). */
void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Berilgan soniya uxlash. */
void sleep_sec(double sec);

#endif
