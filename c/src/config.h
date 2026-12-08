/*
 * config.h — sozlamalar (config.yaml). Standart qiymatlar Python'dagi config.py bilan bir xil.
 */
#ifndef JARVIS_CONFIG_H
#define JARVIS_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

#define CFG_STR 64
#define CFG_MAX_LIST 8

typedef struct {
    int num_hands;                                   /* model.num_hands */
    struct { double min_cutoff, beta, d_cutoff, pose_min_cutoff, pose_beta; } filter;
    struct { double bend_on, bend_off, reach_on, reach_off; } finger;
    struct { double bend_on, bend_off, out_on, out_off, up_max_angle; } thumb;
    struct { double on, off, min_index_reach; } pinch;
    struct {
        double enter_sec, exit_sec, lost_sec, static_hold, static_cooldown, sleep_hold, mute_hold,
            zoom_enter;
    } timing;
    struct { double step; int percent; } volume;
    struct { double gain, accel, deadzone; int max_per_frame; bool natural; } scroll;
    struct { bool enabled; double enter_sec, step, vertical, vertical_cooldown; } sw;   /* "switch" */
    struct {
        bool enabled;
        double distance, window, dominance, cooldown;
        char up[CFG_STR], down[CFG_STR], left[CFG_STR], right[CFG_STR];
    } swipe;
    struct { bool enabled; double speed, accel, deadzone, drag_hold, freeze_sec, right_click_max; } cursor;
    struct { double step; char method[CFG_STR]; } zoom;
    struct { int n; char items[CFG_MAX_LIST][CFG_STR]; } telegram;   /* apps.telegram */
    struct { char backend[CFG_STR]; char token_file[256]; } input;
    bool notify;
} config_t;

void config_defaults(config_t *c);

/*
 * config.yaml ni o'qiydi (YAML'ning bizga kerakli qismi: bo'limlar, "kalit: qiymat",
 * izohlar, qo'shtirnoqlar, [a, b] ro'yxatlar). Xato bo'lsa -1 va err'ga sabab yoziladi.
 * camera/model/performance bo'limlarini Python ko'rish jarayoni ishlatadi, bu yerda e'tiborsiz.
 */
int config_load(config_t *c, const char *path, char *err, size_t errsz);

#endif
