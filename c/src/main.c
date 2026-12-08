/*
 * main.c — jarvisd: qo'l ishoralari bilan kompyuterni boshqarish (C asosiy jarayon).
 *
 * Jarayonlar va oqimlar:
 *
 *   jarvisd (ota jarayon)
 *   ├── signal oqimi   : sigwait(SIGINT, SIGTERM, SIGCHLD, SIGUSR1) — signallarni xavfsiz ushlash
 *   ├── o'quvchi oqim  : bola jarayon pipe'idan kadrlarni o'qiydi -> "eng so'nggi kadr" uyasi
 *   ├── ishlovchi oqim : uyadan kadr oladi -> kuzatuv -> holat mashinasi -> amallar
 *   ├── ulanish oqimi  : GNOME ruxsat dialogini kutadi (input.c)
 *   └── bola jarayon   : python bridge.py (kamera + MediaPipe)
 *
 * O'quvchi va ishlovchi oqimlar "ishlab chiqaruvchi-iste'molchi" (producer-consumer) usulida
 * mutex + shart o'zgaruvchisi (condition variable) orqali bog'langan. Ishlovchi sekinlashsa, eski
 * kadrlar tashlab ketiladi (kechikish to'planmaydi).
 *
 * Ishlatish:
 *   ./c/build/jarvisd                 # oddiy rejim
 *   ./c/build/jarvisd --debug         # Python oynasi bilan
 *   ./c/build/jarvisd --dry-run       # amallar bajarilmaydi, "ACTION ..." qatorlari chiqadi
 *   ./c/build/jarvisd --profile       # har 5 soniyada tezlik hisoboti
 *   ./c/build/jarvisd --replay F      # yozib olingan kadrlarni o'qish (test uchun, kamerasiz)
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <getopt.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "actions.h"
#include "common.h"
#include "config.h"
#include "input.h"
#include "ipc.h"
#include "state_machine.h"
#include "tracking.h"

int portal_selftest(char *err, size_t errsz);

/* ---------------- dastur holati ---------------- */

typedef struct {
    config_t cfg;
    hand_tracker_t tracker;
    controller_t ctrl;
    sys_actions_t act;
    input_backend_t *in;
    bool debug, dry_run, profile;
    double max_seconds;
    /* profil oynasi */
    double w_start, w_cpu, logic_sum, lat_sum, lat_max;
    unsigned long w_frames, w_dropped0;
} app_t;

typedef struct {
    pthread_mutex_t m;
    pthread_cond_t cv;
    frame_t frame;
    unsigned long seq, taken, dropped;
    bool eof;
} slot_t;

static app_t app;
static slot_t slot = { .m = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };
static child_t child = { .pid = -1, .to_child = -1, .from_child = -1 };
static atomic_bool stop_flag;
static atomic_bool child_reaped;

static void request_stop(void)
{
    atomic_store(&stop_flag, true);
    pthread_mutex_lock(&slot.m);
    pthread_cond_broadcast(&slot.cv);
    pthread_mutex_unlock(&slot.m);
}

static void ctrl_log(const char *msg)
{
    log_msg("%s", msg);
}

static double cpu_seconds(void)
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return (double)ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 + (double)ru.ru_stime.tv_sec
         + ru.ru_stime.tv_usec * 1e-6;
}

/* ---------------- bitta kadrni qayta ishlash ---------------- */

static tracked_hand_t hands_buf[MAX_HANDS];
static int hands_n;

static void process_frame(const frame_t *fr)
{
    double t0 = now_monotonic();
    hands_n = tracker_update(&app.tracker, fr->hands, fr->n, fr->t, hands_buf);
    controller_update(&app.ctrl, hands_buf, hands_n, fr->t);
    if (app.profile) {
        double now = now_monotonic();
        app.logic_sum += now - t0;
        double lat = now - fr->t;                 /* ikkala jarayon CLOCK_MONOTONIC ishlatadi */
        app.lat_sum += lat;
        if (lat > app.lat_max)
            app.lat_max = lat;
        app.w_frames++;
    }
}

/* Holatni bola jarayonga yuborish (debug oynasi va moslashuvchan FPS uchun). */
static void send_state(void)
{
    if (child.to_child < 0)
        return;
    char buf[2048];
    int len = 0;
    const char *two = app.ctrl.last_two >= 0 ? TWO_NAMES[app.ctrl.last_two] : "-";
    const char *msg = now_monotonic() - app.act.last_message_t < 2.5 ? app.act.last_message : "";
    const char *inp = !app.in ? "sinov" : input_state(app.in) == IN_READY ? "ready"
                    : input_state(app.in) == IN_FAILED ? "failed" : "connecting";
    len += snprintf(buf + len, sizeof buf - (size_t)len, "S %s %d %s %s %s\n", MODE_NAMES[app.ctrl.mode],
                    app.ctrl.primary_id, two, inp, msg);
    for (int i = 0; i < hands_n && len < (int)sizeof buf - 128; i++) {
        const hand_features_t *f = &hands_buf[i].f;
        len += snprintf(buf + len, sizeof buf - (size_t)len, "P %d %s %.1f %.1f %.3f %d%d%d%d%d\n",
                        hands_buf[i].id, POSE_NAMES[f->pose], f->center.x, f->center.y, f->pinch_index_dist,
                        f->fingers[0], f->fingers[1], f->fingers[2], f->fingers[3], f->fingers[4]);
    }
    len += snprintf(buf + len, sizeof buf - (size_t)len, "E\n");
    /* bloklanmaydigan yozish: bola o'qimay qolsa, holat yo'qolsa ham mayli */
    if (write(child.to_child, buf, (size_t)len) < 0 && errno != EAGAIN)
        child.to_child = -1;
}

static void profile_tick(const char *extra)
{
    if (!app.profile)
        return;
    double now = now_monotonic();
    double wall = now - app.w_start;
    if (wall < 5.0)
        return;
    double cpu = (cpu_seconds() - app.w_cpu) / wall * 100.0;
    unsigned long dropped = slot.dropped - app.w_dropped0;
    double n = app.w_frames ? (double)app.w_frames : 1.0;
    log_msg("PROFIL(C): ishlov %.1f FPS | tashlab ketilgan %lu | mantiq %.3f ms | kechikish %.0f ms "
            "(eng ko'p %.0f) | CPU %.0f%% | %s",
            app.w_frames / wall, dropped, app.logic_sum / n * 1000.0, app.lat_sum / n * 1000.0,
            app.lat_max * 1000.0, cpu, extra);
    app.w_start = now;
    app.w_cpu = cpu_seconds();
    app.w_dropped0 = slot.dropped;
    app.logic_sum = app.lat_sum = app.lat_max = 0;
    app.w_frames = 0;
}

/* ---------------- oqimlar ---------------- */

static void *reader_thread(void *arg)
{
    (void)arg;
    FILE *in = fdopen(child.from_child, "r");
    if (!in) {
        request_stop();
        return NULL;
    }
    frame_t fr;
    while (!atomic_load(&stop_flag) && read_frame(in, &fr) == 1) {
        pthread_mutex_lock(&slot.m);
        if (slot.seq != slot.taken)
            slot.dropped++;                       /* oldingi kadr hali olinmagan: tashlanadi */
        slot.frame = fr;
        slot.seq++;
        pthread_cond_signal(&slot.cv);
        pthread_mutex_unlock(&slot.m);
    }
    pthread_mutex_lock(&slot.m);
    slot.eof = true;
    pthread_cond_broadcast(&slot.cv);
    pthread_mutex_unlock(&slot.m);
    fclose(in);
    return NULL;
}

static void *worker_thread(void *arg)
{
    (void)arg;
    double t_start = now_monotonic();
    frame_t fr;
    for (;;) {
        pthread_mutex_lock(&slot.m);
        while (slot.seq == slot.taken && !slot.eof && !atomic_load(&stop_flag)) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 500000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&slot.cv, &slot.m, &ts);
        }
        if (atomic_load(&stop_flag) || slot.seq == slot.taken) {
            if (slot.eof && !atomic_load(&stop_flag))
                log_msg("Ko'rish jarayoni kadr yubormay qo'ydi");
            pthread_mutex_unlock(&slot.m);
            break;
        }
        fr = slot.frame;
        slot.taken = slot.seq;
        pthread_mutex_unlock(&slot.m);

        process_frame(&fr);
        send_state();
        char extra[64];
        snprintf(extra, sizeof extra, "rejim %s", MODE_NAMES[app.ctrl.mode]);
        profile_tick(extra);
        if (app.max_seconds > 0 && now_monotonic() - t_start >= app.max_seconds)
            break;
    }
    request_stop();
    return NULL;
}

static void *signal_thread(void *arg)
{
    sigset_t *set = arg;
    while (!atomic_load(&stop_flag)) {
        int sig = 0;
        if (sigwait(set, &sig) != 0)
            continue;
        if (sig == SIGCHLD) {
            int st;
            if (child.pid > 0 && waitpid(child.pid, &st, WNOHANG) == child.pid) {
                atomic_store(&child_reaped, true);
                if (WIFSIGNALED(st))
                    log_msg("Ko'rish jarayoni %d-signal (%s) bilan o'ldirildi", WTERMSIG(st), strsignal(WTERMSIG(st)));
                else
                    log_msg("Ko'rish jarayoni tugadi (kod %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
                request_stop();
            }
        } else if (sig == SIGINT || sig == SIGTERM) {
            log_msg("%s olindi: to'xtatilmoqda", sig == SIGINT ? "SIGINT (Ctrl+C)" : "SIGTERM");
            request_stop();
        }
        /* SIGUSR1: asosiy oqim bizni uyg'otdi (to'xtash vaqti) */
    }
    return NULL;
}

/* ---------------- ishga tushirish rejimlari ---------------- */

static int run_replay(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        log_msg("Replay fayli ochilmadi: %s", path);
        return 1;
    }
    frame_t fr;
    while (read_frame(f, &fr) == 1)
        process_frame(&fr);
    fclose(f);
    return 0;
}

static void stop_child(void)
{
    if (child.to_child >= 0) {
        close(child.to_child);                    /* stdin EOF: bola o'zi chiqadi */
        child.to_child = -1;
    }
    if (child.pid <= 0 || atomic_load(&child_reaped))
        return;
    kill(child.pid, SIGTERM);
    for (int i = 0; i < 30; i++) {                /* 3 soniya kutamiz */
        int st;
        pid_t r = waitpid(child.pid, &st, WNOHANG);
        if (r == child.pid || (r < 0 && errno == ECHILD) || atomic_load(&child_reaped))
            return;
        sleep_sec(0.1);
    }
    log_msg("Ko'rish jarayoni javob bermadi: SIGKILL");
    kill(child.pid, SIGKILL);
    waitpid(child.pid, NULL, 0);
}

static void usage(void)
{
    fprintf(stderr,
            "Foydalanish: jarvisd [--debug] [--dry-run] [--profile] [--source MANBA] [--backend auto|portal|uinput|none]\n"
            "                     [--config FAYL | --no-config] [--root PAPKA] [--python YO'L]\n"
            "                     [--max-seconds N] [--replay FAYL] [--selftest-portal]\n");
}

int main(int argc, char **argv)
{
    const char *root = ".", *config_path = NULL, *python = NULL, *source = NULL, *backend = NULL;
    const char *replay = NULL;
    bool no_config = false, selftest = false;
    static struct option opts[] = {
        { "debug", no_argument, 0, 'd' },        { "dry-run", no_argument, 0, 'n' },
        { "profile", no_argument, 0, 'p' },      { "source", required_argument, 0, 's' },
        { "backend", required_argument, 0, 'b' }, { "config", required_argument, 0, 'c' },
        { "no-config", no_argument, 0, 'N' },    { "root", required_argument, 0, 'r' },
        { "python", required_argument, 0, 'P' }, { "max-seconds", required_argument, 0, 'm' },
        { "replay", required_argument, 0, 'R' }, { "selftest-portal", no_argument, 0, 'T' },
        { "help", no_argument, 0, 'h' },         { 0, 0, 0, 0 },
    };
    int o;
    while ((o = getopt_long(argc, argv, "", opts, NULL)) != -1) {
        switch (o) {
        case 'd': app.debug = true; break;
        case 'n': app.dry_run = true; break;
        case 'p': app.profile = true; break;
        case 's': source = optarg; break;
        case 'b': backend = optarg; break;
        case 'c': config_path = optarg; break;
        case 'N': no_config = true; break;
        case 'r': root = optarg; break;
        case 'P': python = optarg; break;
        case 'm': app.max_seconds = atof(optarg); break;
        case 'R': replay = optarg; break;
        case 'T': selftest = true; break;
        default: usage(); return o == 'h' ? 0 : 2;
        }
    }

    if (selftest) {
        char err[256] = "";
        int r = portal_selftest(err, sizeof err);
        printf(r == 0 ? "portal OK: seans yaratildi, qurilmalar tanlandi\n" : "portal XATO: %s\n", err);
        return r == 0 ? 0 : 1;
    }

    /* sozlamalar */
    char cfgbuf[1024], err[512];
    config_defaults(&app.cfg);
    if (!no_config) {
        if (!config_path) {
            snprintf(cfgbuf, sizeof cfgbuf, "%s/config.yaml", root);
            config_path = cfgbuf;
        }
        if (config_load(&app.cfg, config_path, err, sizeof err) != 0) {
            log_msg("Sozlamalar xatosi: %s", err);
            return 2;
        }
    }
    if (backend)
        snprintf(app.cfg.input.backend, sizeof app.cfg.input.backend, "%s", backend);
    if (replay)
        app.dry_run = true;                       /* replay doim xavfsiz: hech narsa bosilmaydi */

    app.in = app.dry_run ? NULL : input_create(&app.cfg);
    sys_actions_init(&app.act, &app.cfg, app.in, app.dry_run, stdout);
    tracker_init(&app.tracker, &app.cfg, app.cfg.num_hands, app.cfg.timing.lost_sec);
    controller_init(&app.ctrl, &app.cfg, &SYS_ACTIONS, &app.act, ctrl_log);

    if (replay)
        return run_replay(replay);

    /* signallar: barcha oqimlarda bloklanadi, faqat signal oqimi sigwait bilan oladi */
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGCHLD);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    signal(SIGPIPE, SIG_IGN);                     /* bola jarayon yopilsa write() xato qaytaradi */

    /* bola jarayon: python bridge.py */
    char py[1024], bridge[1024], cfgarg[1024], maxs[32];
    snprintf(py, sizeof py, "%s", python ? python : "");
    if (!python)
        snprintf(py, sizeof py, "%s/jarvisvenv/bin/python", root);
    snprintf(bridge, sizeof bridge, "%s/bridge.py", root);
    snprintf(cfgarg, sizeof cfgarg, "%s", no_config ? "" : config_path);
    if (access(py, X_OK) != 0 || access(bridge, R_OK) != 0) {
        log_msg("Python yoki bridge.py topilmadi: %s, %s (--root yoki --python bilan ko'rsating)", py, bridge);
        return 2;
    }
    char *args[16];
    int na = 0;
    args[na++] = py;
    args[na++] = bridge;
    if (!no_config) {
        args[na++] = "--config";
        args[na++] = cfgarg;
    }
    if (app.debug)
        args[na++] = "--debug";
    if (source) {
        args[na++] = "--source";
        args[na++] = (char *)source;
    }
    if (app.max_seconds > 0) {
        snprintf(maxs, sizeof maxs, "%g", app.max_seconds + 2);
        args[na++] = "--max-seconds";
        args[na++] = maxs;
    }
    args[na] = NULL;
    if (spawn_child(py, args, &child, err, sizeof err) != 0) {
        log_msg("Ko'rish jarayonini ishga tushirib bo'lmadi: %s", err);
        return 1;
    }

    log_msg("jarvisd ishga tushdi (pid %d, ko'rish jarayoni pid %d)%s. To'xtatish: Ctrl+C", (int)getpid(),
            (int)child.pid, app.dry_run ? " (SINOV: amallar bajarilmaydi)" : "");
    if (app.in)
        input_start_async(app.in);                /* GNOME ruxsat dialogi (bir marta) */
    app.w_start = now_monotonic();
    app.w_cpu = cpu_seconds();

    pthread_t t_sig, t_read, t_work;
    pthread_create(&t_sig, NULL, signal_thread, &set);
    pthread_create(&t_read, NULL, reader_thread, NULL);
    pthread_create(&t_work, NULL, worker_thread, NULL);

    pthread_join(t_work, NULL);                   /* ishlovchi tugaguncha kutamiz */
    request_stop();
    SYS_ACTIONS.release_all(&app.act);            /* xavfsizlik: hamma tugmani qo'yib yuborish */
    stop_child();
    pthread_join(t_read, NULL);
    pthread_kill(t_sig, SIGUSR1);                 /* signal oqimini uyg'otib, tugatamiz */
    pthread_join(t_sig, NULL);
    input_destroy(app.in);
    log_msg("jarvisd to'xtadi");
    return 0;
}
