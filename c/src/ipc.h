/*
 * ipc.h — ko'rish jarayoni (Python, bridge.py) bilan aloqa.
 *
 * Bola jarayon stdout -> ota jarayon:   har kadr uchun matn qatorlari
 *     F <vaqt> <qo'llar soni>
 *     H <chap/o'ng> x0 y0 z0 x1 y1 z1 ... x20 y20 z20      (har qo'l uchun bitta qator)
 * Ota jarayon -> bola jarayon stdin:    holat (debug oynasi va moslashuvchan FPS uchun)
 *     S <rejim> <asosiy_qo'l_id> <ikki_qo'l_ishorasi|-> <xabar...>
 *     P <id> <poza> <cx> <cy> <pinch> <barmoqlar 01011>
 *     E
 */
#ifndef JARVIS_IPC_H
#define JARVIS_IPC_H

#include <stdio.h>
#include <sys/types.h>

#include "common.h"

typedef struct {
    pid_t pid;
    int to_child;      /* bola jarayonning stdin'iga yozish (bloklanmaydigan) */
    int from_child;    /* bola jarayonning stdout'idan o'qish */
} child_t;

/* pipe + fork + dup2 + execv. Muvaffaqiyat: 0. */
int spawn_child(const char *path, char *const argv[], child_t *c, char *err, size_t errsz);

/* Keyingi kadrni o'qiydi: 1 = kadr, 0 = oqim tugadi (EOF). Buzilgan qatorlar o'tkazib yuboriladi. */
int read_frame(FILE *in, frame_t *fr);

#endif
