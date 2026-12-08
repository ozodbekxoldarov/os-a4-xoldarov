/* proc.h — tashqi buyruqlarni ishga tushirish (fork + execvp + pipe + waitpid). */
#ifndef JARVIS_PROC_H
#define JARVIS_PROC_H

#include <stdbool.h>
#include <stddef.h>

/*
 * argv[0] buyrug'ini ishga tushiradi, stdout'ini out ga yig'adi (out NULL bo'lishi mumkin).
 * timeout_ms ichida tugamasa SIGKILL bilan to'xtatiladi. Qaytaradi: chiqish kodi yoki -1.
 */
int run_cmd(char *const argv[], char *out, size_t outsz, int timeout_ms);

/* Buyruq PATH ichida bormi (which). */
bool have_cmd(const char *name);

#endif
