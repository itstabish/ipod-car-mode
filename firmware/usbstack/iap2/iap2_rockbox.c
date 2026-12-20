/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: runs the iAP2 core on its own thread.
 *
 * HID OUT reports arrive on the USB thread, which also delivers the IN
 * transfer completions, so the core cannot run there: sending a second
 * report would wait for a completion that thread can never deliver.
 * The USB thread only copies reports into a ring; this thread does the rest.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include <stdarg.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "powermgmt.h"
#include "power.h"
#include "carmode.h"
#include "iap2_core.h"
#include "iap2_rockbox.h"
#ifdef USB_ENABLE_AUDIO
#include "../usb_audio.h"
#endif

#define RING_SLOTS  96          /* 96 * 64 bytes: a whole 4 KB packet */
#define TICK_PERIOD (HZ / 20)

enum
{
    EV_RX = 1,
    EV_RESET,
};

static struct
{
    uint8_t data[64];
    uint8_t len;
} ring[RING_SLOTS];
static volatile unsigned int ring_head, ring_tail;
static unsigned int ring_dropped;

static struct iap2 core;
static struct event_queue iap2_queue;
/* Deep enough for the playlist and metadata calls the player side makes. */
static long iap2_stack[(DEFAULT_STACK_SIZE * 10) / sizeof(long)];
static const char iap2_thread_name[] = "carmode iap2";
static bool started;
static uint32_t prng;

static uint32_t now_ms(void)
{
    return (uint32_t)current_tick * (1000 / HZ);
}

/* ---- core callbacks ---- */

void iap2_port_send_report(const uint8_t *report, int len)
{
    usb_iap_hid_carmode_send_report(report, len);
}

void iap2_port_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    carmode_logv(fmt, ap);
    va_end(ap);
}

void iap2_port_log_hex(const char *tag, const uint8_t *data, int len)
{
    carmode_log_hex(tag, data, len);
}

uint32_t iap2_port_random(void)
{
    if (prng == 0)
        prng = 0x9e3779b9u ^ (uint32_t)current_tick ^ USEC_TIMER;
    prng ^= prng << 13;
    prng ^= prng >> 17;
    prng ^= prng << 5;
    return prng;
}

int iap2_port_battery_percent(void)
{
    return battery_level();
}

bool iap2_port_charging(void)
{
#if CONFIG_CHARGING
    return charging_state();
#else
    return false;
#endif
}

const struct iap2_identity *iap2_port_identity(void)
{
    /* Fixed UUID made up for Rockpod Car mode. */
    static const struct iap2_identity id =
    {
        .name = "Rockpod",
        .uuid = "7C4A1E52-9B3D-4F06-A8E2-5D61C0F3B9A4",
        .language = "en",
    };
    return &id;
}

void iap2_port_usb_audio(bool start, uint32_t rate)
{
    /* M3 starts the audio stream here; M2 only records the request. */
    carmode_log("car %s USB audio (%lu Hz)", start ? "starts" : "stops",
                (unsigned long)rate);
}

/* ---- thread ---- */

static void drain_ring(void)
{
    while (ring_tail != ring_head)
    {
        unsigned int i = ring_tail % RING_SLOTS;
        iap2_rx_report(&core, ring[i].data, ring[i].len, now_ms());
        ring_tail++;
    }
    if (ring_dropped)
    {
        carmode_log("iAP2 ring full: %u HID reports dropped", ring_dropped);
        ring_dropped = 0;
    }
}

/* Every 10 s while audio packets are going out, say how many. */
static void log_audio_progress(void)
{
#ifdef USB_ENABLE_AUDIO
    static long next_log;
    static int last_sent;
    int sent;

    if (!TIME_AFTER(current_tick, next_log))
        return;
    next_log = current_tick + 10 * HZ;
    sent = usb_audio_get_source_frames_sent();
    if (sent != last_sent)
        carmode_log("USB audio: %d packets sent, %d empty so far", sent,
                    usb_audio_get_source_underflow_count());
    last_sent = sent;
#endif
}

static void iap2_thread(void)
{
    struct queue_event ev;

    while (1)
    {
        /* Only wake up periodically while a link needs timers. */
        queue_wait_w_tmo(&iap2_queue, &ev, core.state == IAP2_LINK_UP ?
                         TICK_PERIOD : TIMEOUT_BLOCK);
        switch (ev.id)
        {
            case EV_RESET:
                ring_tail = ring_head;
                iap2_reset(&core);
                break;
            case EV_RX:
                drain_ring();
                break;
        }
        iap2_tick(&core, now_ms());
        log_audio_progress();
    }
}

/* ---- called from the USB thread ---- */

void carmode_iap2_rx(const unsigned char *report, int len)
{
    unsigned int i;

    if (!started || len <= 0)
        return;
    if (len > 64)
        len = 64;
    if (ring_head - ring_tail >= RING_SLOTS)
    {
        ring_dropped++;
        return;
    }
    i = ring_head % RING_SLOTS;
    memcpy(ring[i].data, report, len);
    ring[i].len = len;
    ring_head++;
    queue_post(&iap2_queue, EV_RX, 0);
}

void carmode_iap2_reset(void)
{
    if (started)
        queue_post(&iap2_queue, EV_RESET, 0);
}

void carmode_iap2_init(void)
{
    if (started)
        return;
    iap2_init(&core);
    queue_init(&iap2_queue, false);
    create_thread(iap2_thread, iap2_stack, sizeof(iap2_stack), 0,
                  iap2_thread_name IF_PRIO(, PRIORITY_SYSTEM) IF_COP(, CPU));
    started = true;
}
