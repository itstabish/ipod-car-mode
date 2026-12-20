/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: USB mode state and the diagnostic log (/.rockbox/carmode.log).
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
#include "config.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "file.h"
#include "rbpaths.h"
#include "usb.h"
#include "version.h"
#include "carmode.h"
#include "usbstack/iap2/iap2_rockbox.h"

#ifdef HAVE_CARMODE

#define LOG_PATH        ROCKBOX_DIR "/carmode.log"
#define LOG_OLD_PATH    ROCKBOX_DIR "/carmode.old.log"
#define LOG_MAX_FILE    (1024 * 1024)
#define LOG_BUF_SIZE    (32 * 1024)
#define FLUSH_INTERVAL  (3 * HZ)
#define HEX_MAX         72

#define CARMODE_EV_FLUSH 1

static int cm_usb_mode = CARMODE_USB_DRIVE;
static int cm_identity = CARMODE_ID_IPOD;

/* Two buffers: writers fill one while the thread writes the other out. */
static char logbuf[2][LOG_BUF_SIZE];
static int active;
static int loglen;
static unsigned long dropped;

static long cm_stack[(DEFAULT_STACK_SIZE * 2) / sizeof(long)];
static const char cm_thread_name[] = "carmode log";
static struct event_queue cm_queue SHAREDBSS_ATTR;
static bool cm_started = false;

void carmode_select(int usb_mode, int identity)
{
    cm_usb_mode = usb_mode == CARMODE_USB_CAR ? CARMODE_USB_CAR
                                              : CARMODE_USB_DRIVE;
    if (identity < CARMODE_ID_IPOD || identity > CARMODE_ID_CAR_ONLY)
        identity = CARMODE_ID_IPOD;
    cm_identity = identity;
}

bool carmode_is_car(void)
{
    return cm_usb_mode == CARMODE_USB_CAR;
}

int carmode_identity(void)
{
    return cm_identity;
}

const char *carmode_describe(void)
{
    if (cm_usb_mode != CARMODE_USB_CAR)
        return "Drive (1D6B:0104, disk on config 1)";
    switch (cm_identity)
    {
        case CARMODE_ID_IPHONE:
            return "Car/iPhone (05AC:12A8, disk cfg 1, audio+iAP cfg 2)";
        case CARMODE_ID_CAR_ONLY:
            return "Car/Car Only (05AC:1261, audio+iAP cfg 1, no disk)";
        default:
            return "Car/iPod (05AC:1261, disk cfg 1, audio+iAP cfg 2)";
    }
}

static void append(const char *s, int n)
{
    int level = disable_irq_save();
    if (loglen + n > LOG_BUF_SIZE)
        dropped += n;
    else
    {
        memcpy(&logbuf[active][loglen], s, n);
        loglen += n;
    }
    restore_irq(level);
}

static int stamp(char *buf, int size)
{
    long t = current_tick;
    return snprintf(buf, size, "%5ld.%02ld ", t / HZ, (t % HZ) * 100 / HZ);
}

void carmode_logv(const char *fmt, va_list ap)
{
    char line[200];
    int n;

    if (cm_usb_mode != CARMODE_USB_CAR)
        return;

    n = stamp(line, sizeof(line));
    n += vsnprintf(line + n, sizeof(line) - n, fmt, ap);
    if (n > (int)sizeof(line) - 1)
        n = sizeof(line) - 1;
    line[n++] = '\n';
    append(line, n);
}

void carmode_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    carmode_logv(fmt, ap);
    va_end(ap);
}

void carmode_log_hex(const char *tag, const void *data, int len)
{
    static const char hexdig[] = "0123456789abcdef";
    char line[80 + HEX_MAX * 3];
    const unsigned char *p = data;
    int n, i, used = len, shown;

    if (cm_usb_mode != CARMODE_USB_CAR)
        return;

    /* Reports are zero padded to their full size; don't print the padding. */
    while (used > 0 && p[used - 1] == 0)
        used--;
    shown = used > HEX_MAX ? HEX_MAX : used;

    n = stamp(line, sizeof(line));
    n += snprintf(line + n, sizeof(line) - n, "%s len=%d:", tag, len);
    for (i = 0; i < shown; i++)
    {
        line[n++] = ' ';
        line[n++] = hexdig[p[i] >> 4];
        line[n++] = hexdig[p[i] & 0xf];
    }
    if (shown < used)
        n += snprintf(line + n, sizeof(line) - n, " ...(+%d)", used - shown);
    if (used < len)
        n += snprintf(line + n, sizeof(line) - n, " [+%d zero]", len - used);
    if (n > (int)sizeof(line) - 1)
        n = sizeof(line) - 1;
    line[n++] = '\n';
    append(line, n);
}

void carmode_log_flush_soon(void)
{
    if (cm_started)
        queue_post(&cm_queue, CARMODE_EV_FLUSH, 0);
}

static int pending(void)
{
    return loglen + (dropped ? 1 : 0);
}

static void flush_now(void)
{
    char note[64];
    int level, n, fd, buf;
    unsigned long lost;

    level = disable_irq_save();
    buf = active;
    n = loglen;
    lost = dropped;
    active ^= 1;
    loglen = 0;
    dropped = 0;
    restore_irq(level);

    if (n == 0 && lost == 0)
        return;

    fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    if (filesize(fd) > LOG_MAX_FILE)
    {
        close(fd);
        remove(LOG_OLD_PATH);
        rename(LOG_PATH, LOG_OLD_PATH);
        fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0)
            return;
    }
    if (lost)
    {
        int k = snprintf(note, sizeof(note),
                         "!! log buffer full, %lu bytes dropped\n", lost);
        write(fd, note, k);
    }
    write(fd, logbuf[buf], n);
    close(fd);
}

static void NORETURN_ATTR cm_thread(void)
{
    struct queue_event ev;
    bool usb_locked = false;
    bool force = false;
    long last_flush = current_tick;

    while (1)
    {
        queue_wait_w_tmo(&cm_queue, &ev, HZ / 2);

        switch (ev.id)
        {
            case SYS_USB_CONNECTED:
                /* The disk is about to go to the USB host: write what we
                 * have, then let go of it until it comes back. */
                flush_now();
                usb_locked = true;
                usb_acknowledge(SYS_USB_CONNECTED_ACK, ev.data);
                break;
            case SYS_USB_DISCONNECTED:
                usb_locked = false;
                break;
            case CARMODE_EV_FLUSH:
                force = true;
                break;
        }

        if (usb_locked || pending() == 0)
            continue;
        if (force || loglen > LOG_BUF_SIZE / 2 ||
            TIME_AFTER(current_tick, last_flush + FLUSH_INTERVAL))
        {
            flush_now();
            last_flush = current_tick;
            force = false;
        }
    }
}

void carmode_init(void)
{
    if (cm_started)
        return;
    queue_init(&cm_queue, true);
    create_thread(cm_thread, cm_stack, sizeof(cm_stack), 0, cm_thread_name
                  IF_PRIO(, PRIORITY_BACKGROUND) IF_COP(, CPU));
    cm_started = true;
    carmode_iap2_init();
}

#endif /* HAVE_CARMODE */
