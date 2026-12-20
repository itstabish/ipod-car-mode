/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: iAP2 device side over USB HID (link layer and control session).
 * Written for Rockbox; RevisionOS (GPL-3.0) was read as a protocol
 * reference only, no code was copied from it.
 *
 * This file is platform independent (no Rockbox headers) so it can be
 * tested on a host. The platform provides the functions declared at the end.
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
#ifndef IAP2_CORE_H
#define IAP2_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IAP2_RX_MAX         4200    /* reassembled bytes from the host */
#define IAP2_MAX_RX_PACKET  4096    /* largest link packet we accept */
#define IAP2_TX_SLOTS       6       /* unacknowledged data packets we keep */
#define IAP2_TX_MAX         800     /* largest link packet we send */
#define IAP2_MAX_CAR_MSGS   128
#define IAP2_MAX_HID        16

enum iap2_play_state
{
    IAP2_STOPPED = 0,
    IAP2_PLAYING = 1,
    IAP2_PAUSED = 2,
};

/* What the player is doing, as the car is told it. */
struct iap2_media
{
    bool has_track;
    uint8_t state;              /* enum iap2_play_state */
    uint64_t id;                /* stable for one track */
    uint32_t duration_ms;
    uint32_t elapsed_ms;
    uint32_t queue_index;       /* 0-based */
    uint32_t queue_count;
    uint16_t track_number;
    uint16_t disc_number;
    bool shuffle;
    uint8_t repeat;             /* 0 off, 1 one, 2 all */
    char title[96];
    char artist[64];
    char album[64];
    char album_artist[64];
    char genre[32];
    char composer[48];
};

enum iap2_remote
{
    IAP2_REMOTE_NONE = 0,
    IAP2_REMOTE_PLAY,           /* resume, or start the playlist */
    IAP2_REMOTE_PAUSE,
    IAP2_REMOTE_PLAY_PAUSE,
    IAP2_REMOTE_NEXT,
    IAP2_REMOTE_PREV,
    IAP2_REMOTE_STOP,
    IAP2_REMOTE_SHUFFLE,        /* toggle */
    IAP2_REMOTE_REPEAT,         /* next mode */
    IAP2_REMOTE_SEEK,           /* arg: position in ms */
};

struct iap2_hid_button
{
    uint8_t report_id;
    uint8_t bit;
    uint16_t usage;
};

enum iap2_link_state
{
    IAP2_LINK_DOWN = 0,
    IAP2_LINK_SYN_RCVD,
    IAP2_LINK_UP,
};

struct iap2_slot
{
    uint8_t buf[IAP2_TX_MAX];
    int len;
    uint8_t seq;
    bool sent;
    int tries;
    uint32_t sent_ms;
};

struct iap2
{
    uint32_t now_ms;

    /* HID reassembly */
    uint8_t rx[IAP2_RX_MAX];
    int rx_len;
    bool rx_active;

    /* link */
    enum iap2_link_state state;
    uint8_t my_seq;         /* last sequence number used */
    uint8_t syn_seq;
    uint8_t peer_seq;       /* last in-order sequence received */
    uint8_t acked;          /* last of our sequence numbers acknowledged */
    uint8_t ctrl_session;
    int window;
    int peer_max;
    uint32_t rto_ms;
    int max_retrans;
    uint8_t syn_payload[64];
    int syn_payload_len;
    uint8_t synack[64];
    int synack_len;
    struct iap2_slot slots[IAP2_TX_SLOTS];
    int head, count;
    uint32_t link_up_count;

    /* control session */
    bool auth_requested;
    bool authenticated;
    bool identified;
    uint16_t car_receives[IAP2_MAX_CAR_MSGS];
    int car_receives_n;
    uint16_t car_current_ma;
    bool usb_audio;

    /* now playing */
    bool np_active;
    uint32_t np_media_mask;
    uint32_t np_pb_mask;
    uint32_t np_poll_ms;
    uint32_t np_sent_ms;
    struct iap2_media media;    /* latest from the player */
    struct iap2_media np_sent;  /* what the car was last told */

    /* car media buttons */
    struct iap2_hid_button hid[IAP2_MAX_HID];
    int hid_count;
    bool hid_report_ids;
    uint8_t hid_last[8];
};

/* The device name and UUID the car is told after identification. */
struct iap2_identity
{
    const char *name;
    const char *uuid;
    const char *language;
};

void iap2_init(struct iap2 *s);
/* USB disconnected or configuration changed: drop all state. */
void iap2_reset(struct iap2 *s);
/* One HID OUT report: report ID, link control byte, data. */
void iap2_rx_report(struct iap2 *s, const uint8_t *report, int len,
                    uint32_t now_ms);
/* Call regularly (every 50 ms or so) for retransmissions. */
void iap2_tick(struct iap2 *s, uint32_t now_ms);

/* ---- Provided by the platform ---- */
/* Send one complete HID IN report (ID byte first, full declared size). */
void iap2_port_send_report(const uint8_t *report, int len);
void iap2_port_log(const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void iap2_port_log_hex(const char *tag, const uint8_t *data, int len);
uint32_t iap2_port_random(void);
int iap2_port_battery_percent(void);
bool iap2_port_charging(void);
const struct iap2_identity *iap2_port_identity(void);
/* The car started (true) or stopped (false) USB device mode audio. */
void iap2_port_usb_audio(bool start, uint32_t rate);
/* Fill in the current player state. */
void iap2_port_get_media(struct iap2_media *m);
/* Carry out a playback command from the car. */
void iap2_port_remote(enum iap2_remote action, uint32_t arg);

#endif /* IAP2_CORE_H */
