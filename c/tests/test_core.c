/*
 * test_core.c — C qismining birlik testlari (kamera va MediaPipe kerak emas).
 *   make test   yoki   make asan  (xotira xatolarini AddressSanitizer bilan tekshirish)
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"
#include "config.h"
#include "geometry.h"
#include "hand_state.h"
#include "input.h"
#include "motion.h"
#include "one_euro.h"
#include "proc.h"
#include "state_machine.h"

static int fails = 0, checks = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            fails++;                                                           \
            fprintf(stderr, "XATO %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
        }                                                                      \
    } while (0)

/* ---------------- filtr ---------------- */

static void test_one_euro(void)
{
    one_euro_t f;
    oe_init(&f, 1.0, 0.01, 1.0);
    double v = 0;
    for (int i = 0; i < 30; i++)
        v = oe_filter(&f, 5.0, i / 30.0);
    CHECK(fabs(v - 5.0) < 1e-12, "doimiy signal o'zgarmasligi kerak: %f", v);

    /* titrash kamayishi */
    oe_init(&f, 1.0, 0.01, 1.0);
    srand(1);
    double sr = 0, so = 0, mr = 0, mo = 0;
    double raw[300], out[300];
    for (int i = 0; i < 300; i++) {
        raw[i] = 100 + ((rand() % 600) / 100.0 - 3.0);
        out[i] = oe_filter(&f, raw[i], i / 30.0);
    }
    for (int i = 30; i < 300; i++) {
        mr += raw[i];
        mo += out[i];
    }
    mr /= 270;
    mo /= 270;
    for (int i = 30; i < 300; i++) {
        sr += (raw[i] - mr) * (raw[i] - mr);
        so += (out[i] - mo) * (out[i] - mo);
    }
    CHECK(sqrt(so) < sqrt(sr) * 0.4, "filtr titrashni kamaytirishi kerak");

    /* tez harakatda kam kechikish */
    oe_init(&f, 1.0, 0.05, 1.0);
    for (int i = 0; i < 30; i++)
        v = oe_filter(&f, i * 20.0, i / 30.0);
    CHECK(fabs(v - 29 * 20.0) < 60, "tez harakatda kechikish katta: %f", v);
}

/* ---------------- histerezis, geometriya, poza ---------------- */

static void test_schmitt(void)
{
    schmitt_t s;
    schmitt_init(&s, 10, 5, false);
    double in[] = { 4, 9, 11, 8, 6, 4, 9 };
    bool exp[] = { 0, 0, 1, 1, 1, 0, 0 };
    for (int i = 0; i < 7; i++)
        CHECK(schmitt_update(&s, in[i]) == exp[i], "schmitt yuqori #%d", i);
    schmitt_init(&s, 0.28, 0.38, true);
    double in2[] = { 0.5, 0.3, 0.25, 0.33, 0.37, 0.40, 0.3 };
    bool exp2[] = { 0, 0, 1, 1, 1, 0, 0 };
    for (int i = 0; i < 7; i++)
        CHECK(schmitt_update(&s, in2[i]) == exp2[i], "schmitt past #%d", i);
}

static void test_geometry(void)
{
    vec3_t a = { 0, 0, 0 }, b = { 1, 0, 0 }, c = { 2, 0, 0 }, d = { 0, 1, 0 };
    CHECK(fabs(g_angle(a, b, c) - 180.0) < 1e-9, "to'g'ri chiziq 180");
    CHECK(fabs(g_angle(d, a, b) - 90.0) < 1e-9, "to'g'ri burchak 90");
    CHECK(g_angle(a, a, b) == 180.0, "nol uzunlik -> 180");
}

static void test_classify(void)
{
    CHECK(classify_pose(0, 0, 0, 0, 0, 0) == POSE_FIST, "musht");
    CHECK(classify_pose(1, 0, 0, 0, 0, 1) == POSE_THUMB_UP, "bosh barmoq yuqoriga");
    CHECK(classify_pose(1, 0, 0, 0, 0, 0) == POSE_FIST, "yonga qaragan bosh barmoq = musht");
    CHECK(classify_pose(0, 1, 0, 0, 0, 0) == POSE_POINT, "bir barmoq");
    CHECK(classify_pose(1, 1, 0, 0, 0, 0) == POSE_CURSOR, "L shakl");
    CHECK(classify_pose(1, 1, 1, 0, 0, 0) == POSE_TWO, "ikki barmoq");
    CHECK(classify_pose(0, 1, 1, 1, 0, 0) == POSE_THREE, "uch barmoq");
    CHECK(classify_pose(0, 1, 1, 1, 1, 0) == POSE_PALM, "kaft");
    CHECK(classify_pose(1, 0, 0, 0, 1, 0) == POSE_SHAKA, "shaka");
    CHECK(classify_pose(0, 0, 1, 0, 0, 0) == POSE_UNKNOWN, "noma'lum");
}

/* ---------------- config ---------------- */

static const char *write_tmp(const char *text)
{
    static char path[64];
    snprintf(path, sizeof path, "/tmp/jarvis_cfg_XXXXXX");
    int fd = mkstemp(path);
    if (write(fd, text, strlen(text)) < 0)
        perror("write");
    close(fd);
    return path;
}

static void test_config(void)
{
    config_t c;
    char err[256];
    config_defaults(&c);
    CHECK(c.num_hands == 2 && fabs(c.pinch.on - 0.28) < 1e-12, "standart qiymatlar");

    const char *p = write_tmp("# izoh\n"
                              "camera:\n  source: \"http://x:8080/video\"   # e'tiborsiz\n"
                              "gestures:\n  pinch:\n    \"on\": 0.31\n    \"off\": 0.41\n"
                              "  thumb:\n    up_max_angle: 60\n"
                              "scroll:\n  natural: false\n  max_per_frame: 4\n"
                              "swipe:\n  right: workspace_right\n"
                              "apps:\n  telegram: [a-app, \"b.app\"]\n"
                              "notify: false\n");
    int r = config_load(&c, p, err, sizeof err);
    CHECK(r == 0, "config o'qilishi kerak: %s", err);
    CHECK(fabs(c.pinch.on - 0.31) < 1e-12 && fabs(c.pinch.off - 0.41) < 1e-12, "qo'shtirnoqli on/off");
    CHECK(fabs(c.thumb.up_max_angle - 60) < 1e-12, "3 darajali kalit");
    CHECK(!c.scroll.natural && c.scroll.max_per_frame == 4, "bool va int");
    CHECK(!strcmp(c.swipe.right, "workspace_right"), "satr: %s", c.swipe.right);
    CHECK(c.telegram.n == 2 && !strcmp(c.telegram.items[1], "b.app"), "ro'yxat");
    CHECK(!c.notify, "bo'limsiz kalit");
    CHECK(fabs(c.scroll.gain - 4.0) < 1e-12, "berilmagan qiymat standartligicha qoladi");
    unlink(p);

    p = write_tmp("scroll:\n  gian: 2\n");
    config_defaults(&c);
    CHECK(config_load(&c, p, err, sizeof err) != 0 && strstr(err, "scroll.gian"), "noma'lum kalit xato berishi kerak");
    unlink(p);
    p = write_tmp("scroll:\n  gain: abc\n");
    CHECK(config_load(&c, p, err, sizeof err) != 0, "noto'g'ri son xato berishi kerak");
    unlink(p);

    /* loyihaning haqiqiy config.yaml fayli */
    config_defaults(&c);
    r = config_load(&c, "../config.yaml", err, sizeof err);
    CHECK(r == 0, "loyiha config.yaml: %s", err);
    CHECK(fabs(c.pinch.on - 0.28) < 1e-12, "config.yaml pinch.on");
}

/* ---------------- siltash ---------------- */

static swipe_dir_t run_swipe(double x0, double y0, double x1, double y1, int n)
{
    swipe_t s;
    swipe_init(&s, 1.6, 0.5, 0.8, 1.5);
    swipe_dir_t got = SWIPE_NONE;
    int f = 0;
    for (int i = 0; i < 10; i++, f++)
        swipe_update(&s, 1, x0, y0, f / 30.0);
    for (int i = 0; i < n; i++, f++) {
        double k = (double)i / (n - 1);
        swipe_dir_t d = swipe_update(&s, 1, x0 + (x1 - x0) * k, y0 + (y1 - y0) * k, f / 30.0);
        if (d != SWIPE_NONE && got == SWIPE_NONE)
            got = d;
    }
    return got;
}

static void test_swipe(void)
{
    CHECK(run_swipe(0, 0, 3, 0, 12) == SWIPE_RIGHT, "o'ngga");
    CHECK(run_swipe(3, 0, 0, 0, 12) == SWIPE_LEFT, "chapga");
    CHECK(run_swipe(0, 3, 0, 0, 12) == SWIPE_UP, "yuqoriga");
    CHECK(run_swipe(0, 0, 0, 3, 12) == SWIPE_DOWN, "pastga");
    CHECK(run_swipe(0, 0, 3, 0, 120) == SWIPE_NONE, "sekin siljish siltash emas");
    CHECK(run_swipe(0, 0, 2, 2, 12) == SWIPE_NONE, "diagonal hisoblanmaydi");
}

/* ---------------- tugmalar, jarayonlar ---------------- */

static void test_keys_and_proc(void)
{
    CHECK(key_find("Alt") && key_find("Alt")->keysym == 0xFFE9 && key_find("Alt")->evdev == 56, "Alt");
    CHECK(key_find("Hyper") == NULL, "noma'lum tugma");
    CHECK(button_code("left") == 0x110 && button_code("x") == -1, "sichqoncha tugmalari");

    char out[64];
    int rc = run_cmd((char *const[]){ "echo", "salom", NULL }, out, sizeof out, 2000);
    CHECK(rc == 0 && !strcmp(out, "salom\n"), "echo: rc=%d out=%s", rc, out);
    double t0 = now_monotonic();
    rc = run_cmd((char *const[]){ "sleep", "5", NULL }, NULL, 0, 200);
    CHECK(rc == -1 && now_monotonic() - t0 < 1.5, "vaqt chegarasi: rc=%d", rc);
    rc = run_cmd((char *const[]){ "bunday-buyruq-yoq-12345", NULL }, NULL, 0, 2000);
    CHECK(rc == 127, "topilmagan buyruq 127 qaytaradi: %d", rc);
    CHECK(have_cmd("sh") && !have_cmd("bunday-buyruq-yoq-12345"), "have_cmd");
}

/* ---------------- holat mashinasi (soxta amallar bilan) ---------------- */

static char rec[4096];

static void r_add(const char *s)
{
    strncat(rec, s, sizeof rec - strlen(rec) - 1);
    strncat(rec, ";", sizeof rec - strlen(rec) - 1);
}
static void r_int(void *c, int n) { (void)c; char b[32]; snprintf(b, sizeof b, "n%d", n); r_add(b); }
static void r_str(void *c, const char *s) { (void)c; r_add(s); }
static void r_mv(void *c, double x, double y) { (void)c; (void)x; (void)y; r_add("move"); }
static void r_btn(void *c, const char *s, bool d) { (void)c; r_add(d ? "down" : "up"); (void)s; }
static void r_play(void *c) { (void)c; r_add("play"); }
static void r_tg(void *c) { (void)c; r_add("telegram"); }
static void r_mute(void *c) { (void)c; r_add("mute"); }
static void r_rel(void *c) { (void)c; r_add("release"); }
static void r_bool(void *c, bool b) { (void)c; r_add(b ? "true" : "false"); }
static void r_wrel(void *c) { (void)c; r_add("wrel"); }

static const actions_if_t REC = {
    .volume = r_int, .scroll = r_int, .swipe = r_str, .pointer_move = r_mv, .button = r_btn, .click = r_str,
    .zoom = r_int, .mute_toggle = r_mute, .play_pause = r_play, .open_telegram = r_tg, .release_all = r_rel,
    .notify = r_str, .overview = r_bool, .window_step = r_bool, .window_release = r_wrel,
};

static tracked_hand_t hand(pose_t pose)
{
    tracked_hand_t h;
    memset(&h, 0, sizeof h);
    h.id = 1;
    h.f.pose = pose;
    h.f.palm = 100;
    h.f.center = (vec2_t){ 300, 300 };
    h.f.pinch_index_dist = h.f.pinch_middle_dist = 1.0;
    return h;
}

static void test_state_machine(void)
{
    config_t cfg;
    config_defaults(&cfg);
    controller_t c;

    rec[0] = '\0';
    controller_init(&c, &cfg, &REC, NULL, NULL);
    tracked_hand_t h = hand(POSE_THUMB_UP);
    for (int i = 0; i < 60; i++)
        controller_update(&c, &h, 1, i / 30.0);
    CHECK(!strcmp(rec, "play;"), "bosh barmoq bir marta: %s", rec);

    rec[0] = '\0';
    controller_init(&c, &cfg, &REC, NULL, NULL);
    h = hand(POSE_TWO);
    for (int i = 0; i < 10; i++)
        controller_update(&c, &h, 1, i / 30.0);
    CHECK(c.mode == MODE_SCROLL, "skroll rejimi: %s", MODE_NAMES[c.mode]);
    h = hand(POSE_FIST);
    controller_update(&c, &h, 1, 10 / 30.0);
    CHECK(c.mode == MODE_IDLE, "musht darhol to'xtatadi");
    for (int i = 11; i < 30; i++)
        controller_update(&c, NULL, 0, i / 30.0);
    CHECK(strstr(rec, "release") != NULL, "qo'l yo'qolsa release_all: %s", rec);

    rec[0] = '\0';
    controller_init(&c, &cfg, &REC, NULL, NULL);
    tracked_hand_t two[2] = { hand(POSE_PALM), hand(POSE_PALM) };
    two[1].id = 2;
    two[1].f.center.x = 500;
    for (int i = 0; i < 30; i++)
        controller_update(&c, two, 2, i / 30.0);
    CHECK(c.mode == MODE_SLEEP, "2 kaft -> uxlash: %s", MODE_NAMES[c.mode]);
}

int main(void)
{
    test_one_euro();
    test_schmitt();
    test_geometry();
    test_classify();
    test_config();
    test_swipe();
    test_keys_and_proc();
    test_state_machine();
    printf("%d ta tekshiruv, %d ta xato\n", checks, fails);
    return fails ? 1 : 0;
}
