/*
 * ipc.c — bola jarayonni ishga tushirish va kadrlarni o'qish.
 *
 *   pipe(to)   : ota -> bola (bolaning stdin'i)
 *   pipe(from) : bola -> ota (bolaning stdout'i)
 *   fork(), bolada: dup2(to[0], 0), dup2(from[1], 1), signal maskasini tiklash, execv()
 *   ota: keraksiz uchlarni yopadi, yozish uchini O_NONBLOCK qiladi (bola sekinlashsa ota qotmasin)
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int spawn_child(const char *path, char *const argv[], child_t *c, char *err, size_t errsz)
{
    int to[2], from[2];
    if (pipe2(to, O_CLOEXEC) < 0) {
        snprintf(err, errsz, "pipe: %s", strerror(errno));
        return -1;
    }
    if (pipe2(from, O_CLOEXEC) < 0) {
        snprintf(err, errsz, "pipe: %s", strerror(errno));
        close(to[0]);
        close(to[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        snprintf(err, errsz, "fork: %s", strerror(errno));
        close(to[0]);
        close(to[1]);
        close(from[0]);
        close(from[1]);
        return -1;
    }
    if (pid == 0) {                                   /* bola jarayon */
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);        /* ota bloklagan signallarni tiklash */
        signal(SIGPIPE, SIG_DFL);
        dup2(to[0], STDIN_FILENO);
        dup2(from[1], STDOUT_FILENO);
        execv(path, argv);
        fprintf(stderr, "execv %s: %s\n", path, strerror(errno));
        _exit(127);
    }
    close(to[0]);                                     /* ota jarayon */
    close(from[1]);
    int fl = fcntl(to[1], F_GETFL);
    fcntl(to[1], F_SETFL, fl | O_NONBLOCK);
    c->pid = pid;
    c->to_child = to[1];
    c->from_child = from[0];
    return 0;
}

static int parse_hand(char *line, detection_t *d)
{
    char *p = line + 1;
    while (*p == ' ')
        p++;
    char *sp = strchr(p, ' ');
    if (!sp)
        return -1;
    size_t n = (size_t)(sp - p);
    if (n >= sizeof d->handedness)
        n = sizeof d->handedness - 1;
    memcpy(d->handedness, p, n);
    d->handedness[n] = '\0';
    if (!strcmp(d->handedness, "-"))
        d->handedness[0] = '\0';
    p = sp;
    double v[NUM_LANDMARKS * 3];
    for (int i = 0; i < NUM_LANDMARKS * 3; i++) {
        char *end;
        v[i] = strtod(p, &end);
        if (end == p)
            return -1;
        p = end;
    }
    for (int j = 0; j < NUM_LANDMARKS; j++) {
        d->p[j].x = v[3 * j];
        d->p[j].y = v[3 * j + 1];
        d->p[j].z = v[3 * j + 2];
    }
    return 0;
}

int read_frame(FILE *in, frame_t *fr)
{
    char *line = NULL;
    size_t cap = 0;
    int rc = 0;
    while (getline(&line, &cap, in) > 0) {
        if (line[0] != 'F')
            continue;                                 /* boshqa qatorlar: e'tiborsiz */
        int n = 0;
        if (sscanf(line + 1, "%lf %d", &fr->t, &n) != 2 || n < 0)
            continue;
        fr->n = 0;
        bool ok = true;
        for (int i = 0; i < n; i++) {
            if (getline(&line, &cap, in) <= 0 || line[0] != 'H') {
                ok = false;
                break;
            }
            if (fr->n < MAX_HANDS && parse_hand(line, &fr->hands[fr->n]) == 0)
                fr->n++;
        }
        if (!ok)
            continue;
        rc = 1;
        break;
    }
    free(line);
    return rc;
}
