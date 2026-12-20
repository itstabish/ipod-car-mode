/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: glue between the iAP HID class driver and the iAP2 core.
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
#ifndef IAP2_ROCKBOX_H
#define IAP2_ROCKBOX_H

#include <stdint.h>

/* Start the iAP2 thread (once, at boot). */
void carmode_iap2_init(void);
/* Queue one HID OUT report (USB thread). */
void carmode_iap2_rx(const unsigned char *report, int len);
/* Interface went away or came back: drop the link. */
void carmode_iap2_reset(void);

/* Provided by usb_iap_hid.c: send one complete IN report, waiting for the
 * previous one to finish. Must not be called on the USB thread. */
void usb_iap_hid_carmode_send_report(const uint8_t *report, int len);

#endif /* IAP2_ROCKBOX_H */
