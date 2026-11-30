/* SPDX-License-Identifier: GPL-3.0-only
 * Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE). */
/* For the Windows build of restore_check.c alone: the calls hostsim.c's multi-process renders make, which the checker
 * never runs, under the names a Windows C library does not have. */
#ifndef WIN32_SYS_WAIT_H
#define WIN32_SYS_WAIT_H
#include <sys/types.h>
static inline int fork(void) { return -1; }
static inline int pipe(int fd[2]) { (void)fd; return -1; }
static inline int waitpid(int pid, int *status, int options) { (void)pid; (void)status; (void)options; return -1; }
#define WIFEXITED(s) ((void)(s), 0)
#define WEXITSTATUS(s) ((void)(s), 1)
#endif
