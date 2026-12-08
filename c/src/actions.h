/*
 * actions.h — holat mashinasi chaqiradigan real amallar (input_backend/system_actions.py nusxasi).
 * Ovoz/media/ilova uchun tizim buyruqlari (wpctl, playerctl, busctl, gio, gdbus, notify-send),
 * klaviatura/sichqoncha uchun kiritish qatlami ishlatiladi.
 *
 * dry_run rejimida hech narsa bajarilmaydi: har bir chaqiruv stdout'ga "ACTION ..." qatori bo'lib
 * yoziladi (Python bilan moslik testi shu qatorlarni solishtiradi).
 */
#ifndef JARVIS_ACTIONS_H
#define JARVIS_ACTIONS_H

#include <stdbool.h>
#include <stdio.h>

#include "config.h"
#include "input.h"
#include "state_machine.h"

typedef struct {
    const config_t *cfg;
    input_backend_t *in;
    bool dry_run;
    FILE *dry_out;
    bool overview_open;
    double last_wait_log;
    char last_message[160];
    double last_message_t;
} sys_actions_t;

extern const actions_if_t SYS_ACTIONS;

void sys_actions_init(sys_actions_t *a, const config_t *cfg, input_backend_t *in, bool dry_run, FILE *dry_out);

/* Ilovaning .desktop faylini qidirish (opendir/readdir). Topilsa 0. */
int find_desktop_file(const config_t *cfg, char *out, size_t outsz);

#endif
