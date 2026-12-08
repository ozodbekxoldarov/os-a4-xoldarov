/*
 * proc.c — tashqi buyruqni bola jarayonda ishga tushirish.
 *
 *   pipe()  -> bola jarayonning stdout'i uchun kanal
 *   fork()  -> bola jarayon yaratiladi
 *   bola:   dup2(pipe, 1); stderr -> /dev/null; execvp(buyruq)
 *   ota:    poll() bilan vaqt chegarasida o'qiydi; vaqt tugasa kill(SIGKILL); waitpid() bilan
 *           "zombi" qolmasligi uchun bola jarayon holati yig'ib olinadi.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "proc.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "common.h"

int run_cmd(char *const argv[], char *out, size_t outsz, int timeout_ms)
{
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {                                  /* bola jarayon */
        /* ota jarayonda bloklangan signallar bolaga ham o'tadi: tiklaymiz */
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        dup2(fds[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            dup2(devnull, STDIN_FILENO);
        }
        execvp(argv[0], argv);
        _exit(127);                                  /* buyruq topilmadi */
    }

    close(fds[1]);                                   /* ota jarayon */
    size_t used = 0;
    if (out && outsz)
        out[0] = '\0';
    double deadline = now_monotonic() + timeout_ms / 1000.0;
    bool timed_out = false;
    for (;;) {
        int left = (int)((deadline - now_monotonic()) * 1000.0);
        if (left <= 0) {
            timed_out = true;
            break;
        }
        struct pollfd pfd = { .fd = fds[0], .events = POLLIN };
        int r = poll(&pfd, 1, left);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0) {
            timed_out = true;
            break;
        }
        char buf[512];
        ssize_t n = read(fds[0], buf, sizeof buf);
        if (n <= 0)
            break;                                   /* EOF: bola stdout'ni yopdi */
        if (out && used + 1 < outsz) {
            size_t take = (size_t)n < outsz - 1 - used ? (size_t)n : outsz - 1 - used;
            memcpy(out + used, buf, take);
            used += take;
            out[used] = '\0';
        }
    }
    close(fds[0]);
    if (timed_out)
        kill(pid, SIGKILL);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (timed_out || !WIFEXITED(status))
        return -1;
    return WEXITSTATUS(status);
}

bool have_cmd(const char *name)
{
    const char *path = getenv("PATH");
    if (!path)
        return false;
    char *copy = strdup(path), *save = NULL;
    bool found = false;
    for (char *dir = strtok_r(copy, ":", &save); dir && !found; dir = strtok_r(NULL, ":", &save)) {
        char full[1024];
        snprintf(full, sizeof full, "%s/%s", dir, name);
        found = access(full, X_OK) == 0;
    }
    free(copy);
    return found;
}
