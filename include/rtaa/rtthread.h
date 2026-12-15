/* SPDX-License-Identifier: GPL-3.0-only */
/**
 * @file rtthread.h
 * @brief RT-Thread tick clock and heap allocator adapters.
 */
#ifndef RTAA_RTTHREAD_H
#define RTAA_RTTHREAD_H
#include "rtaa/tls.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** Zero-initialize this single-owner state before sampling the clock. */
typedef struct
{
    uint64_t ticks;   /**< Extended tick count seeded by the first sample. */
    uint32_t last;    /**< Low 32 bits of the most recent tick sample. */
    bool initialized; /**< True after the first sample. */
} rtaa_rtthread_clock;
/**
     * @brief Extend the low 32 bits of rt_tick_get() and convert to milliseconds.
     * Serialize calls and sample less than 2^32 ticks apart to track wraparound.
     * @param[in,out] clock Borrowed pointer to persistent rtaa_rtthread_clock storage.
     * @return Extended time in whole milliseconds rounded down, or zero for NULL.
     */
uint64_t rtaa_rtthread_now_ms(void *clock);
/**
     * @brief Obtain a stateless allocator backed by the RT-Thread heap.
     * @return Callback table by value with NULL context. Allocation uses rt_calloc
     * and returns zeroed storage or NULL on failure. Release each allocation once
     * through the matching release callback, which calls rt_free.
     */
rtaa_allocator rtaa_rtthread_allocator(void);
#ifdef __cplusplus
}
#endif
#endif
