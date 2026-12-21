/* nbt_carplay host test: the two clock helpers of cp_util.c (declared in cp_clock.h), for the USB host tests.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 * Host test only. So that the USB host tests do not link cp_util.c, which reads files and the state directory. Same
 * behaviour as cp_util.c's: a condition variable on CLOCK_MONOTONIC and the deadlines that go with it.
 *
 * Build: part of every USB host test (see the header comment of each test_usb_*_host.c).
 */
#include <pthread.h>
#include <time.h>
#include "cp_clock.h"

void cond_init_mono(pthread_cond_t* c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}

void deadline_mono(struct timespec* t, unsigned ms)
{
    clock_gettime(CLOCK_MONOTONIC, t);
    t->tv_sec += ms / 1000;
    t->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        t->tv_sec++;
        t->tv_nsec -= 1000000000L;
    }
}
