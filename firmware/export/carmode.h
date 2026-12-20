/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: USB mode selection (Drive / Car) and the car diagnostic log.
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
#ifndef __CARMODE_H__
#define __CARMODE_H__

#include <stdarg.h>
#include <stdbool.h>
#include "config.h"
#include "gcc_extensions.h"

/* Values of the "USB mode" setting */
#define CARMODE_USB_DRIVE       0   /* plain USB drive, generic ID */
#define CARMODE_USB_CAR         1   /* Apple ID, audio + iAP interface */

/* Values of the "Car USB identity" setting (used in Car mode only) */
#define CARMODE_ID_IPOD         0   /* 05AC:1261, disk on config 1, audio+iAP on config 2 */
#define CARMODE_ID_IPHONE       1   /* 05AC:12A8, same layout as iPod */
#define CARMODE_ID_CAR_ONLY     2   /* 05AC:1261, audio+iAP on config 1, no disk */

/* Drive mode ID: Linux Foundation "Multifunction Composite Gadget".
 * Personal use only; get a pid.codes ID before publishing a build. */
#define CARMODE_DRIVE_VID       0x1D6B
#define CARMODE_DRIVE_PID       0x0104
#define CARMODE_APPLE_VID       0x05AC
#define CARMODE_IPOD_PID        0x1261
#define CARMODE_IPHONE_PID      0x12A8

#if !defined(BOOTLOADER) && defined(HAVE_USBSTACK) && defined(USB_ENABLE_IAP_HID)
#define HAVE_CARMODE

/* Start the log writer thread. Call once at boot, before USB monitoring. */
void carmode_init(void);
/* Record the mode for this USB connection (from the settings). */
void carmode_select(int usb_mode, int identity);
bool carmode_is_car(void);
int carmode_identity(void);
const char *carmode_describe(void);

/* Append a line to /.rockbox/carmode.log (Car mode only). Safe to call
 * from interrupt context: it only formats into a RAM buffer, and a
 * background thread writes that buffer to disk every few seconds. */
void carmode_log(const char *fmt, ...) ATTRIBUTE_PRINTF(1, 2);
void carmode_logv(const char *fmt, va_list ap);
/* Same, followed by the bytes in hex (trailing zero padding is summarised). */
void carmode_log_hex(const char *tag, const void *data, int len);
/* Ask the writer thread to flush as soon as it can. */
void carmode_log_flush_soon(void);

#else
static inline bool carmode_is_car(void) { return false; }
static inline int carmode_identity(void) { return CARMODE_ID_IPOD; }
#define carmode_log(...) do { } while (0)
#define carmode_log_hex(t, d, l) do { (void)(d); } while (0)
#define carmode_log_flush_soon() do { } while (0)
#endif

#endif /* __CARMODE_H__ */
