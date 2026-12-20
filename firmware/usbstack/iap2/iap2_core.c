/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: iAP2 device side over USB HID (link layer and control session).
 *
 * Wire formats:
 *   HID report:   [report ID][link control][data...]
 *                 link control bit 0: continues a previous report,
 *                 bit 1: more reports follow.
 *   Link packet:  FF 5A, length (2, whole packet), control, seq, ack,
 *                 session, header checksum, [payload, payload checksum].
 *                 Checksums are the two's complement of the byte sum.
 *   Control msg:  40 40, length (2, whole message), message ID (2),
 *                 parameters: length (2, incl. 4 byte header), ID (2), data.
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
#include <string.h>
#include "iap2_core.h"

#define CTL_SYN 0x80
#define CTL_ACK 0x40
#define CTL_EAK 0x20
#define CTL_RST 0x10

#define LCB_CONTINUE 0x01
#define LCB_MORE     0x02

/* Control session messages */
#define MSG_REQ_AUTH_CERT       0xAA00
#define MSG_AUTH_CERT           0xAA01
#define MSG_REQ_AUTH_CHALLENGE  0xAA02
#define MSG_AUTH_RESPONSE       0xAA03
#define MSG_AUTH_FAILED         0xAA04
#define MSG_AUTH_SUCCEEDED      0xAA05
#define MSG_START_IDENT         0x1D00
#define MSG_IDENT_INFO          0x1D01
#define MSG_IDENT_ACCEPTED      0x1D02
#define MSG_IDENT_REJECTED      0x1D03
#define MSG_CARPLAY_AVAIL       0x4300
#define MSG_DEVICE_INFO_UPDATE  0x4E09
#define MSG_DEVICE_LANG_UPDATE  0x4E0A
#define MSG_DEVICE_UUID_UPDATE  0x4E0C
#define MSG_START_POWER         0xAE00
#define MSG_POWER_UPDATE        0xAE01
#define MSG_STOP_POWER          0xAE02
#define MSG_POWER_SOURCE        0xAE03
#define MSG_START_USB_AUDIO     0xDA00
#define MSG_USB_AUDIO_INFO      0xDA01
#define MSG_STOP_USB_AUDIO      0xDA02

static const uint8_t probe[6] = { 0xFF, 0x55, 0x02, 0x00, 0xEE, 0x10 };

/* HID IN reports in our report descriptor: ID and bytes after the ID. */
static const struct { uint8_t id, size; } in_reports[] =
{
    { 1, 12 }, { 2, 14 }, { 3, 20 }, { 4, 63 },
};
#define NUM_IN_REPORTS ((int)(sizeof(in_reports) / sizeof(in_reports[0])))

static void link_reset(struct iap2 *s);

/* ------------------------------------------------------------------ */
/* Helpers                                                              */

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = v >> 8;
    p[1] = v & 0xff;
}

static uint8_t checksum(const uint8_t *p, int len)
{
    uint8_t sum = 0;
    while (len-- > 0)
        sum += *p++;
    return (uint8_t)(0x100 - sum);
}

static const char *msg_name(uint16_t id)
{
    switch (id)
    {
        case MSG_REQ_AUTH_CERT:      return "RequestAuthenticationCertificate";
        case MSG_AUTH_CERT:          return "AuthenticationCertificate";
        case MSG_REQ_AUTH_CHALLENGE: return "RequestAuthenticationChallengeResponse";
        case MSG_AUTH_RESPONSE:      return "AuthenticationResponse";
        case MSG_AUTH_FAILED:        return "AuthenticationFailed";
        case MSG_AUTH_SUCCEEDED:     return "AuthenticationSucceeded";
        case MSG_START_IDENT:        return "StartIdentification";
        case MSG_IDENT_INFO:         return "IdentificationInformation";
        case MSG_IDENT_ACCEPTED:     return "IdentificationAccepted";
        case MSG_IDENT_REJECTED:     return "IdentificationRejected";
        case MSG_CARPLAY_AVAIL:      return "CarPlayAvailability";
        case MSG_DEVICE_INFO_UPDATE: return "DeviceInformationUpdate";
        case MSG_DEVICE_LANG_UPDATE: return "DeviceLanguageUpdate";
        case MSG_DEVICE_UUID_UPDATE: return "DeviceUUIDUpdate";
        case MSG_START_POWER:        return "StartPowerUpdates";
        case MSG_POWER_UPDATE:       return "PowerUpdate";
        case MSG_STOP_POWER:         return "StopPowerUpdates";
        case MSG_POWER_SOURCE:       return "PowerSourceUpdate";
        case MSG_START_USB_AUDIO:    return "StartUSBDeviceModeAudio";
        case MSG_USB_AUDIO_INFO:     return "USBDeviceModeAudioInformation";
        case MSG_STOP_USB_AUDIO:     return "StopUSBDeviceModeAudio";
        case 0x5000: return "StartNowPlayingUpdates";
        case 0x5001: return "NowPlayingUpdate";
        case 0x4C01: return "MediaLibraryInformation";
        case 0x4C02: return "StopMediaLibraryInformation";
        case 0x4C04: return "MediaLibraryUpdate";
        case 0x4C05: return "StopMediaLibraryUpdates";
        case 0x4C08: return "PlayMediaLibraryCollection";
        case 0x4C09: return "PlayMediaLibrarySpecial";
        case 0x6801: return "DeviceHIDReport";
        case 0xEA02: return "RequestAppLaunch";
        case 0x5002: return "StopNowPlayingUpdates";
        case 0x5003: return "SetNowPlayingInformation";
        case 0x4C00: return "StartMediaLibraryInformation";
        case 0x4C03: return "StartMediaLibraryUpdates";
        case 0x4C06: return "PlayMediaLibraryCurrentSelection";
        case 0x4C07: return "PlayMediaLibraryItems";
        case 0x6800: return "StartHID";
        case 0x6802: return "AccessoryHIDReport";
        case 0x6803: return "StopHID";
        case 0x4E03: return "StartBluetoothConnectionUpdates";
        case 0x0B00: return "StartBluetoothPairing";
        case 0xEA00: return "StartExternalAccessoryProtocolSession";
        case 0xFFFA: return "StartLocationInformation";
        default:     return "?";
    }
}

/* Find parameter `id` in a parameter list. Returns data and sets *len. */
static const uint8_t *find_param(const uint8_t *p, int len, uint16_t id,
                                 int *out_len)
{
    while (len >= 4)
    {
        int plen = be16(p);
        if (plen < 4 || plen > len)
            return NULL;
        if (be16(p + 2) == id)
        {
            *out_len = plen - 4;
            return p + 4;
        }
        p += plen;
        len -= plen;
    }
    return NULL;
}

static bool car_takes(const struct iap2 *s, uint16_t id)
{
    for (int i = 0; i < s->car_receives_n; i++)
        if (s->car_receives[i] == id)
            return true;
    return false;
}

/* ------------------------------------------------------------------ */
/* HID transmit                                                         */

/* Split one frame (link packet or probe) into HID IN reports. */
static void send_frame(struct iap2 *s, const uint8_t *frame, int len)
{
    uint8_t report[1 + 63];
    int id = in_reports[NUM_IN_REPORTS - 1].id;
    int size = in_reports[NUM_IN_REPORTS - 1].size;
    int off = 0;
    (void)s;

    for (int i = 0; i < NUM_IN_REPORTS; i++)
    {
        if (len + 1 <= in_reports[i].size)
        {
            id = in_reports[i].id;
            size = in_reports[i].size;
            break;
        }
    }

    while (off < len)
    {
        int cap = size - 1;
        int chunk = len - off < cap ? len - off : cap;
        uint8_t lcb = 0;
        if (off > 0)
            lcb |= LCB_CONTINUE;
        if (off + chunk < len)
            lcb |= LCB_MORE;
        report[0] = id;
        report[1] = lcb;
        memcpy(report + 2, frame + off, chunk);
        memset(report + 2 + chunk, 0, cap - chunk);
        iap2_port_send_report(report, 1 + size);
        off += chunk;
    }
}

/* ------------------------------------------------------------------ */
/* Link layer                                                           */

static int encode_packet(uint8_t *out, uint8_t ctl, uint8_t seq, uint8_t ack,
                         uint8_t session, const uint8_t *payload, int plen)
{
    int len = 9 + (plen > 0 ? plen + 1 : 0);
    out[0] = 0xFF;
    out[1] = 0x5A;
    put16(out + 2, len);
    out[4] = ctl;
    out[5] = seq;
    out[6] = ack;
    out[7] = session;
    out[8] = checksum(out, 8);
    if (plen > 0)
    {
        memcpy(out + 9, payload, plen);
        out[9 + plen] = checksum(payload, plen);
    }
    return len;
}

static void log_packet(const char *dir, const uint8_t *p, int len)
{
    iap2_port_log("%s ctl=%02x%s%s%s%s seq=%u ack=%u sess=%u len=%d", dir,
                  p[4], p[4] & CTL_SYN ? " SYN" : "",
                  p[4] & CTL_ACK ? " ACK" : "",
                  p[4] & CTL_EAK ? " EAK" : "",
                  p[4] & CTL_RST ? " RST" : "",
                  p[5], p[6], p[7], len);
}

static void send_bare(struct iap2 *s, uint8_t ctl)
{
    uint8_t pkt[9];
    encode_packet(pkt, ctl, s->my_seq, s->peer_seq, 0, NULL, 0);
    log_packet("TX", pkt, 9);
    send_frame(s, pkt, 9);
}

static void send_slot(struct iap2 *s, struct iap2_slot *slot)
{
    /* Always carry the latest acknowledgement. */
    slot->buf[6] = s->peer_seq;
    slot->buf[8] = checksum(slot->buf, 8);
    log_packet(slot->tries ? "TX (resend)" : "TX", slot->buf, slot->len);
    send_frame(s, slot->buf, slot->len);
    slot->sent = true;
    slot->tries++;
    slot->sent_ms = s->now_ms;
}

static void pump(struct iap2 *s)
{
    int in_flight = 0;
    for (int i = 0; i < s->count; i++)
    {
        struct iap2_slot *slot = &s->slots[(s->head + i) % IAP2_TX_SLOTS];
        if (slot->sent)
        {
            in_flight++;
            continue;
        }
        if (in_flight >= s->window)
            break;
        send_slot(s, slot);
        in_flight++;
    }
}

static bool link_send(struct iap2 *s, uint8_t session,
                      const uint8_t *payload, int plen)
{
    struct iap2_slot *slot;

    if (s->state != IAP2_LINK_UP)
    {
        iap2_port_log("link not up, message dropped");
        return false;
    }
    if (s->count >= IAP2_TX_SLOTS)
    {
        iap2_port_log("TX queue full, message dropped");
        return false;
    }
    if (10 + plen > IAP2_TX_MAX || 10 + plen > s->peer_max)
    {
        iap2_port_log("message of %d bytes too long, dropped", plen);
        return false;
    }
    slot = &s->slots[(s->head + s->count) % IAP2_TX_SLOTS];
    s->count++;
    s->my_seq++;
    slot->seq = s->my_seq;
    slot->len = encode_packet(slot->buf, CTL_ACK, s->my_seq, s->peer_seq,
                              session, payload, plen);
    slot->sent = false;
    slot->tries = 0;
    pump(s);
    return true;
}

/* The host acknowledged our packets up to and including `ack`. */
static void take_ack(struct iap2 *s, uint8_t ack)
{
    uint8_t outstanding = (uint8_t)(s->my_seq - s->acked);
    uint8_t advance = (uint8_t)(ack - s->acked);

    if (advance == 0 || advance > outstanding)
        return;
    s->acked = ack;
    while (s->count > 0)
    {
        struct iap2_slot *slot = &s->slots[s->head];
        if ((uint8_t)(s->acked - slot->seq) >= 0x80)
            break;
        s->head = (s->head + 1) % IAP2_TX_SLOTS;
        s->count--;
    }
    pump(s);
}

static void session_link_up(struct iap2 *s);
static void control_message(struct iap2 *s, const uint8_t *msg, int len);
static void now_playing_poll(struct iap2 *s, bool force);

static void link_up(struct iap2 *s)
{
    s->state = IAP2_LINK_UP;
    s->acked = s->syn_seq;
    s->link_up_count++;
    iap2_port_log("iAP2 link up (window %d, max packet %d, retransmit %lu ms)",
                  s->window, s->peer_max, (unsigned long)s->rto_ms);
    session_link_up(s);
}

static void take_syn(struct iap2 *s, uint8_t seq, const uint8_t *p, int len)
{
    int i;

    if (len < 10 || len > (int)sizeof(s->syn_payload) || (len - 10) % 3 != 0)
    {
        iap2_port_log("SYN with bad parameter length %d, ignored", len);
        return;
    }
    if (p[0] != 1)
        iap2_port_log("SYN link version %u (expected 1), trying anyway", p[0]);

    /* The same SYN again: our SYN+ACK was lost, send it again. */
    if (s->state == IAP2_LINK_SYN_RCVD && len == s->syn_payload_len &&
        memcmp(p, s->syn_payload, len) == 0 && seq == s->peer_seq)
    {
        uint8_t pkt[9 + 64 + 1];
        int n = encode_packet(pkt, CTL_SYN | CTL_ACK, s->syn_seq, s->peer_seq,
                              0, s->synack, s->synack_len);
        log_packet("TX (resend)", pkt, n);
        send_frame(s, pkt, n);
        return;
    }

    link_reset(s);
    memcpy(s->syn_payload, p, len);
    s->syn_payload_len = len;

    s->window = p[1] ? p[1] : 1;
    if (s->window > IAP2_TX_SLOTS)
        s->window = IAP2_TX_SLOTS;
    s->peer_max = be16(p + 2);
    if (s->peer_max < 32)
        s->peer_max = 32;
    s->rto_ms = be16(p + 4);
    if (s->rto_ms < 100)
        s->rto_ms = 100;
    s->max_retrans = p[8];
    s->ctrl_session = 0;
    for (i = 10; i + 2 < len; i += 3)
    {
        iap2_port_log("  session id %u type %u version %u%s", p[i], p[i + 1],
                      p[i + 2], p[i + 1] == 0 ? " (control)" :
                      p[i + 1] == 1 ? " (file transfer)" :
                      p[i + 1] == 2 ? " (external accessory)" : "");
        if (p[i + 1] == 0 && s->ctrl_session == 0)
            s->ctrl_session = p[i];
    }
    iap2_port_log("  host params: version %u, max outstanding %u, max packet "
                  "%u, retransmit %u ms, cumulative ack %u ms, retries %u, "
                  "max cumulative acks %u", p[0], p[1], be16(p + 2),
                  be16(p + 4), be16(p + 6), p[8], p[9]);
    if (s->ctrl_session == 0)
    {
        iap2_port_log("SYN without a control session, ignored");
        return;
    }

    /* Accept the host's parameters, limiting the packet size to ours. */
    memcpy(s->synack, p, len);
    s->synack_len = len;
    if (be16(p + 2) > IAP2_MAX_RX_PACKET)
        put16(s->synack + 2, IAP2_MAX_RX_PACKET);
    if (be16(p + 4) < 100)
        put16(s->synack + 4, 100);

    s->peer_seq = seq;
    s->syn_seq = (uint8_t)(iap2_port_random() & 0x7f) + 1;
    s->my_seq = s->syn_seq;
    s->acked = s->syn_seq;
    s->state = IAP2_LINK_SYN_RCVD;

    {
        uint8_t pkt[9 + 64 + 1];
        int n = encode_packet(pkt, CTL_SYN | CTL_ACK, s->syn_seq, s->peer_seq,
                              0, s->synack, s->synack_len);
        log_packet("TX", pkt, n);
        send_frame(s, pkt, n);
    }
}

static void handle_packet(struct iap2 *s, const uint8_t *p, int len)
{
    uint8_t ctl = p[4], seq = p[5], ack = p[6], session = p[7];
    const uint8_t *payload = NULL;
    int plen = 0;

    if (checksum(p, 8) != p[8])
    {
        iap2_port_log("RX header checksum wrong, packet dropped");
        iap2_port_log_hex("  bad", p, len);
        return;
    }
    if (len > 9)
    {
        if (len < 11)
        {
            iap2_port_log("RX packet length %d invalid, dropped", len);
            return;
        }
        payload = p + 9;
        plen = len - 10;
        if (checksum(payload, plen) != p[len - 1])
        {
            iap2_port_log("RX payload checksum wrong, packet dropped");
            iap2_port_log_hex("  bad", p, len);
            return;
        }
    }
    log_packet("RX", p, len);

    if (ctl & CTL_RST)
    {
        iap2_port_log("host reset the link");
        link_reset(s);
        return;
    }

    if (ctl & CTL_SYN)
    {
        /* Some hosts answer our SYN+ACK with SYN+ACK instead of ACK. */
        if ((ctl & CTL_ACK) && s->state == IAP2_LINK_SYN_RCVD &&
            ack == s->syn_seq)
        {
            s->peer_seq = seq;
            send_bare(s, CTL_ACK);
            link_up(s);
            return;
        }
        take_syn(s, seq, payload, plen);
        return;
    }

    if (s->state == IAP2_LINK_DOWN)
    {
        iap2_port_log("packet before link sync, ignored");
        return;
    }

    if (ctl & CTL_ACK)
    {
        if (s->state == IAP2_LINK_SYN_RCVD)
        {
            if (ack == s->syn_seq)
                link_up(s);
            else
                iap2_port_log("ACK %u does not match our SYN %u", ack,
                              s->syn_seq);
        }
        else
            take_ack(s, ack);
    }

    if (ctl & CTL_EAK)
    {
        iap2_port_log_hex("  EAK (ignored, retransmit on timeout)",
                          payload, plen);
        return;
    }

    if (plen == 0)
        return;

    if (s->state != IAP2_LINK_UP)
    {
        iap2_port_log("data before link up, ignored");
        return;
    }
    if (seq == (uint8_t)(s->peer_seq + 1))
    {
        s->peer_seq = seq;
        send_bare(s, CTL_ACK);
        if (session == s->ctrl_session)
            control_message(s, payload, plen);
        else
        {
            iap2_port_log("data on session %u (not control), ignored",
                          session);
            iap2_port_log_hex("  data", payload, plen);
        }
    }
    else if ((uint8_t)(s->peer_seq - seq) < 0x80)
    {
        iap2_port_log("duplicate packet seq %u, acknowledging again", seq);
        send_bare(s, CTL_ACK);
    }
    else
    {
        iap2_port_log("out of order packet seq %u (expected %u), dropped",
                      seq, (uint8_t)(s->peer_seq + 1));
        send_bare(s, CTL_ACK);
    }
}

/* Process everything reassembled from one HID report set. */
static void process_rx(struct iap2 *s)
{
    const uint8_t *p = s->rx;
    int rem = s->rx_len;

    while (rem > 0)
    {
        if (rem >= 6 && memcmp(p, probe, 6) == 0)
        {
            iap2_port_log("iAP2 detect received, answering");
            if (s->state != IAP2_LINK_DOWN)
                link_reset(s);
            send_frame(s, probe, sizeof(probe));
            p += 6;
            rem -= 6;
            continue;
        }
        if (rem >= 9 && p[0] == 0xFF && p[1] == 0x5A)
        {
            int len = be16(p + 2);
            if (len < 9 || len > rem)
            {
                iap2_port_log("RX packet length %d with %d bytes, dropped",
                              len, rem);
                iap2_port_log_hex("  bad", p, rem);
                break;
            }
            iap2_port_log_hex("RX raw", p, len);
            handle_packet(s, p, len);
            p += len;
            rem -= len;
            continue;
        }
        {
            int i;
            for (i = 0; i < rem && p[i] == 0; i++)
                ;
            if (i < rem)
            {
                if (rem >= 2 && p[0] == 0x55)
                    iap2_port_log("looks like iAP1, ignored");
                iap2_port_log_hex("RX unrecognised", p, rem);
            }
        }
        break;
    }
    s->rx_len = 0;
}

void iap2_rx_report(struct iap2 *s, const uint8_t *report, int len,
                    uint32_t now_ms)
{
    uint8_t lcb;
    int n;

    s->now_ms = now_ms;
    if (len < 3)
        return;
    lcb = report[1];
    n = len - 2;
    if (lcb & ~(LCB_CONTINUE | LCB_MORE))
    {
        iap2_port_log("HID report with link control %02x, ignored", lcb);
        return;
    }
    if (!(lcb & LCB_CONTINUE))
    {
        if (s->rx_active && s->rx_len > 0)
            iap2_port_log("incomplete report set dropped (%d bytes)",
                          s->rx_len);
        s->rx_len = 0;
    }
    else if (!s->rx_active)
    {
        iap2_port_log("continuation report without a start, ignored");
        return;
    }
    if (s->rx_len + n > (int)sizeof(s->rx))
    {
        iap2_port_log("report set too long, dropped");
        s->rx_len = 0;
        s->rx_active = false;
        return;
    }
    memcpy(s->rx + s->rx_len, report + 2, n);
    s->rx_len += n;
    if (lcb & LCB_MORE)
    {
        s->rx_active = true;
        return;
    }
    s->rx_active = false;
    process_rx(s);
}

void iap2_tick(struct iap2 *s, uint32_t now_ms)
{
    s->now_ms = now_ms;
    if (s->state != IAP2_LINK_UP)
        return;
    now_playing_poll(s, false);
    if (s->state != IAP2_LINK_UP)
        return;
    for (int i = 0; i < s->count; i++)
    {
        struct iap2_slot *slot = &s->slots[(s->head + i) % IAP2_TX_SLOTS];
        if (!slot->sent || now_ms - slot->sent_ms < s->rto_ms)
            continue;
        if (slot->tries > s->max_retrans)
        {
            iap2_port_log("no ACK for seq %u after %d tries, link down",
                          slot->seq, slot->tries);
            link_reset(s);
            return;
        }
        send_slot(s, slot);
    }
}

/* ------------------------------------------------------------------ */
/* Control session                                                      */

#define MSG_LIB_START_INFO      0x4C00
#define MSG_LIB_INFO            0x4C01
#define MSG_LIB_STOP_INFO       0x4C02
#define MSG_LIB_START_UPDATES   0x4C03
#define MSG_LIB_UPDATE          0x4C04
#define MSG_LIB_STOP_UPDATES    0x4C05
#define MSG_LIB_PLAY_CURRENT    0x4C06
#define MSG_LIB_PLAY_ITEMS      0x4C07
#define MSG_LIB_PLAY_COLLECTION 0x4C08
#define MSG_LIB_PLAY_SPECIAL    0x4C09
#define MSG_NP_START            0x5000
#define MSG_NP_UPDATE           0x5001
#define MSG_NP_STOP             0x5002
#define MSG_NP_SET              0x5003
#define MSG_HID_START           0x6800
#define MSG_HID_REPORT          0x6802
#define MSG_HID_STOP            0x6803

/* NowPlayingUpdate media item attributes (group 0) */
#define MI_PERSISTENT_ID    0x00
#define MI_TITLE            0x01
#define MI_MEDIA_TYPE       0x02
#define MI_DURATION         0x04
#define MI_ALBUM            0x06
#define MI_TRACK_NUMBER     0x07
#define MI_TRACK_COUNT      0x08
#define MI_DISC_NUMBER      0x09
#define MI_ARTIST           0x0C
#define MI_ALBUM_ARTIST     0x0E
#define MI_GENRE            0x10
#define MI_COMPOSER         0x12
#define MI_COMPILATION      0x13
#define MI_LIKE_SUPPORTED   0x15
#define MI_BANNED           0x18
#define MI_CHAPTER_COUNT    0x1B

/* NowPlayingUpdate playback attributes (group 1) */
#define PB_STATE            0x00
#define PB_POSITION         0x01
#define PB_QUEUE_INDEX      0x02
#define PB_QUEUE_COUNT      0x03
#define PB_CHAPTER_INDEX    0x04
#define PB_SHUFFLE          0x05
#define PB_REPEAT           0x06
#define PB_APP_NAME         0x07
#define PB_LIBRARY_UID      0x08
#define PB_SPEED            0x0C
#define PB_SEEKABLE         0x0D
#define PB_APP_BUNDLE       0x10

#define DEFAULT_MEDIA_MASK  ((1u << MI_PERSISTENT_ID) | (1u << MI_TITLE) | \
                             (1u << MI_DURATION) | (1u << MI_ALBUM) | \
                             (1u << MI_ARTIST))
#define DEFAULT_PB_MASK     ((1u << PB_STATE) | (1u << PB_POSITION) | \
                             (1u << PB_QUEUE_INDEX) | (1u << PB_QUEUE_COUNT))

#define LIBRARY_UID         "ROCKPOD-LIBRARY-1"
#define APP_NAME            "Music"
#define APP_BUNDLE          "com.apple.Music"

#define MEDIA_POLL_MS       500
#define POSITION_EVERY_MS   1000

struct builder
{
    uint8_t buf[IAP2_TX_MAX - 10];
    int used;
    bool ok;
};

/* One builder: messages are built and queued one at a time. */
static struct builder txb;

static void msg_begin(struct builder *b, uint16_t id)
{
    b->buf[0] = 0x40;
    b->buf[1] = 0x40;
    put16(b->buf + 4, id);
    b->used = 6;
    b->ok = true;
}

static void msg_param(struct builder *b, uint16_t id, const void *data, int len)
{
    if (!b->ok || b->used + 4 + len > (int)sizeof(b->buf))
    {
        b->ok = false;
        return;
    }
    put16(b->buf + b->used, 4 + len);
    put16(b->buf + b->used + 2, id);
    if (len)
        memcpy(b->buf + b->used + 4, data, len);
    b->used += 4 + len;
}

static void msg_u8(struct builder *b, uint16_t id, uint8_t v)
{
    msg_param(b, id, &v, 1);
}

static void msg_u16(struct builder *b, uint16_t id, uint16_t v)
{
    uint8_t raw[2];
    put16(raw, v);
    msg_param(b, id, raw, 2);
}

static void msg_u32(struct builder *b, uint16_t id, uint32_t v)
{
    uint8_t raw[4] = { v >> 24, (v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff };
    msg_param(b, id, raw, 4);
}

static void msg_u64(struct builder *b, uint16_t id, uint64_t v)
{
    uint8_t raw[8];
    for (int i = 0; i < 8; i++)
        raw[i] = (uint8_t)(v >> (56 - 8 * i));
    msg_param(b, id, raw, 8);
}

static void msg_str(struct builder *b, uint16_t id, const char *str)
{
    msg_param(b, id, str, strlen(str) + 1);
}

/* Group parameter: open with msg_group_begin, close with msg_group_end. */
static int msg_group_begin(struct builder *b, uint16_t id)
{
    int at = b->used;
    msg_param(b, id, NULL, 0);
    return at;
}

static void msg_group_end(struct builder *b, int at)
{
    if (b->ok)
        put16(b->buf + at, b->used - at);
}

static bool msg_send(struct iap2 *s, struct builder *b)
{
    uint16_t id = be16(b->buf + 4);
    if (!b->ok)
    {
        iap2_port_log("CTRL TX %04x %s: too long, not sent", id, msg_name(id));
        return false;
    }
    put16(b->buf + 2, b->used);
    iap2_port_log("CTRL TX %04x %s (%d bytes)", id, msg_name(id), b->used);
    return link_send(s, s->ctrl_session, b->buf, b->used);
}

static bool send_empty(struct iap2 *s, uint16_t id)
{
    msg_begin(&txb, id);
    return msg_send(s, &txb);
}

/* Bit mask of the sub-parameter IDs in a group (attribute request lists). */
static uint32_t id_mask(const uint8_t *p, int len, uint32_t fallback)
{
    uint32_t mask = 0;
    if (!p)
        return fallback;
    while (len >= 4 && be16(p) >= 4 && be16(p) <= len)
    {
        if (be16(p + 2) < 32)
            mask |= 1u << be16(p + 2);
        len -= be16(p);
        p += be16(p);
    }
    return mask;
}

static void session_reset(struct iap2 *s)
{
    s->auth_requested = false;
    s->authenticated = false;
    s->identified = false;
    s->car_receives_n = 0;
    s->car_current_ma = 0;
    s->np_active = false;
    s->hid_count = 0;
    memset(s->hid_last, 0, sizeof(s->hid_last));
    if (s->usb_audio)
    {
        s->usb_audio = false;
        iap2_port_usb_audio(false, 0);
    }
}

static void session_link_up(struct iap2 *s)
{
    session_reset(s);
    s->auth_requested = send_empty(s, MSG_REQ_AUTH_CERT);
}

static void send_challenge(struct iap2 *s, int cert_len)
{
    uint8_t challenge[32];
    /* Older (RSA) certificates are larger and take a 20-byte challenge. */
    int n = cert_len > 800 ? 20 : 32;
    for (int i = 0; i < n; i += 4)
    {
        uint32_t r = iap2_port_random();
        for (int k = 0; k < 4 && i + k < n; k++)
            challenge[i + k] = r >> (8 * k);
    }
    msg_begin(&txb, MSG_REQ_AUTH_CHALLENGE);
    msg_param(&txb, 0, challenge, n);
    msg_send(s, &txb);
}

static void log_string_param(const char *what, const uint8_t *p, int len,
                             uint16_t id)
{
    char text[64];
    int n = 0;
    const uint8_t *v = find_param(p, len, id, &n);
    if (!v)
        return;
    if (n > (int)sizeof(text) - 1)
        n = sizeof(text) - 1;
    memcpy(text, v, n);
    text[n] = '\0';
    iap2_port_log("  %s: %s", what, text);
}

static void log_msg_list(const char *what, const uint8_t *v, int n)
{
    static const char hexd[] = "0123456789abcdef";
    char line[160];
    int used = 0;
    iap2_port_log("  %s (%d):", what, n / 2);
    for (int i = 0; i + 1 < n; i += 2)
    {
        uint16_t id = be16(v + i);
        if (used > (int)sizeof(line) - 6)
        {
            line[used] = '\0';
            iap2_port_log("   %s", line);
            used = 0;
        }
        line[used++] = ' ';
        line[used++] = hexd[id >> 12];
        line[used++] = hexd[(id >> 8) & 15];
        line[used++] = hexd[(id >> 4) & 15];
        line[used++] = hexd[id & 15];
    }
    line[used] = '\0';
    if (used)
        iap2_port_log("   %s", line);
}

static void take_identification(struct iap2 *s, const uint8_t *p, int len)
{
    const struct iap2_identity *me = iap2_port_identity();
    const uint8_t *v;
    int n = 0;

    log_string_param("name", p, len, 0);
    log_string_param("model", p, len, 1);
    log_string_param("manufacturer", p, len, 2);
    log_string_param("serial", p, len, 3);
    log_string_param("firmware", p, len, 4);
    log_string_param("hardware", p, len, 5);

    v = find_param(p, len, 6, &n);
    if (v)
        log_msg_list("messages it sends", v, n);
    s->car_receives_n = 0;
    v = find_param(p, len, 7, &n);
    if (v)
    {
        log_msg_list("messages it receives", v, n);
        for (int i = 0; i + 1 < n && s->car_receives_n < IAP2_MAX_CAR_MSGS;
             i += 2)
            s->car_receives[s->car_receives_n++] = be16(v + i);
    }
    v = find_param(p, len, 8, &n);
    if (v && n == 1)
        iap2_port_log("  power capability: %u", v[0]);
    v = find_param(p, len, 9, &n);
    if (v && n == 2)
        iap2_port_log("  max current from device: %u mA", be16(v));
    {
        const uint8_t *q = p;
        int rem = len;
        while (rem >= 4)
        {
            int plen = be16(q);
            uint16_t id = be16(q + 2);
            if (plen < 4 || plen > rem)
                break;
            if (id > 9)
                iap2_port_log("  param %u (%d bytes)", id, plen - 4);
            q += plen;
            rem -= plen;
        }
    }

    if (!send_empty(s, MSG_IDENT_ACCEPTED))
        return;
    s->identified = true;
    iap2_port_log("identification accepted: the car should list the iPod now");

    if (car_takes(s, MSG_DEVICE_UUID_UPDATE))
    {
        msg_begin(&txb, MSG_DEVICE_UUID_UPDATE);
        msg_str(&txb, 0, me->uuid);
        msg_send(s, &txb);
    }
    if (car_takes(s, MSG_DEVICE_LANG_UPDATE))
    {
        msg_begin(&txb, MSG_DEVICE_LANG_UPDATE);
        msg_str(&txb, 0, me->language);
        msg_send(s, &txb);
    }
    if (car_takes(s, MSG_DEVICE_INFO_UPDATE))
    {
        msg_begin(&txb, MSG_DEVICE_INFO_UPDATE);
        msg_str(&txb, 0, me->name);
        msg_send(s, &txb);
    }
}

static void send_power_update(struct iap2 *s, uint32_t mask)
{
    int pct = iap2_port_battery_percent();
    uint16_t cur = s->car_current_ma && s->car_current_ma < 1500 ?
                   s->car_current_ma : 1500;

    if (pct < 0)
        pct = 0;
    if (pct > 100)
        pct = 100;
    msg_begin(&txb, MSG_POWER_UPDATE);
    if (mask & (1u << 0))
        msg_u16(&txb, 0, cur);          /* max current drawn from car */
    if (mask & (1u << 1))
        msg_u8(&txb, 1, 1);             /* will charge if power present */
    if (mask & (1u << 4))
        msg_u8(&txb, 4, 1);             /* accessory power mode */
    if (mask & (1u << 5))
        msg_u8(&txb, 5, iap2_port_charging() ? 1 : 2);  /* charging state */
    if (mask & (1u << 6))
        msg_u16(&txb, 6, pct);          /* battery level, percent */
    msg_send(s, &txb);
}

/* ---- now playing ---- */

static void media_group(struct builder *b, const struct iap2_media *m,
                        uint32_t mask)
{
    int g = msg_group_begin(b, 0);
    if (mask & (1u << MI_PERSISTENT_ID))
        msg_u64(b, MI_PERSISTENT_ID, m->id);
    if (mask & (1u << MI_TITLE))
        msg_str(b, MI_TITLE, m->title[0] ? m->title : "Unknown");
    if (mask & (1u << MI_MEDIA_TYPE))
        msg_u8(b, MI_MEDIA_TYPE, 0);    /* music */
    if ((mask & (1u << MI_DURATION)) && m->duration_ms)
        msg_u32(b, MI_DURATION, m->duration_ms);
    if ((mask & (1u << MI_ALBUM)) && m->album[0])
        msg_str(b, MI_ALBUM, m->album);
    if ((mask & (1u << MI_TRACK_NUMBER)) && m->track_number)
        msg_u16(b, MI_TRACK_NUMBER, m->track_number);
    if ((mask & (1u << MI_DISC_NUMBER)) && m->disc_number)
        msg_u16(b, MI_DISC_NUMBER, m->disc_number);
    if ((mask & (1u << MI_ARTIST)) && m->artist[0])
        msg_str(b, MI_ARTIST, m->artist);
    if ((mask & (1u << MI_ALBUM_ARTIST)) && m->album_artist[0])
        msg_str(b, MI_ALBUM_ARTIST, m->album_artist);
    if ((mask & (1u << MI_GENRE)) && m->genre[0])
        msg_str(b, MI_GENRE, m->genre);
    if ((mask & (1u << MI_COMPOSER)) && m->composer[0])
        msg_str(b, MI_COMPOSER, m->composer);
    if (mask & (1u << MI_COMPILATION))
        msg_u8(b, MI_COMPILATION, 0);
    for (int a = MI_LIKE_SUPPORTED; a <= MI_BANNED; a++)
        if (mask & (1u << a))
            msg_u8(b, a, 0);
    if (mask & (1u << MI_CHAPTER_COUNT))
        msg_u16(b, MI_CHAPTER_COUNT, 0);
    /* Artwork (0x1A) needs the file transfer session: a later milestone. */
    msg_group_end(b, g);
}

static void playback_group(struct builder *b, const struct iap2_media *m,
                           uint32_t mask, bool position_only)
{
    int g = msg_group_begin(b, 1);
    if (!position_only && (mask & (1u << PB_STATE)))
        msg_u8(b, PB_STATE, m->state);
    if (mask & (1u << PB_POSITION))
        msg_u32(b, PB_POSITION, m->elapsed_ms);
    if (!position_only)
    {
        if (mask & (1u << PB_QUEUE_INDEX))
            msg_u32(b, PB_QUEUE_INDEX, m->queue_index);
        if (mask & (1u << PB_QUEUE_COUNT))
            msg_u32(b, PB_QUEUE_COUNT, m->queue_count);
        if (mask & (1u << PB_CHAPTER_INDEX))
            msg_u32(b, PB_CHAPTER_INDEX, 0);
        if (mask & (1u << PB_SHUFFLE))
            msg_u8(b, PB_SHUFFLE, m->shuffle ? 1 : 0);
        if (mask & (1u << PB_REPEAT))
            msg_u8(b, PB_REPEAT, m->repeat <= 2 ? m->repeat : 0);
        if (mask & (1u << PB_APP_NAME))
            msg_str(b, PB_APP_NAME, APP_NAME);
        if (mask & (1u << PB_LIBRARY_UID))
            msg_str(b, PB_LIBRARY_UID, LIBRARY_UID);
        if (mask & (1u << PB_SPEED))
            msg_u16(b, PB_SPEED, 100);
        if (mask & (1u << PB_SEEKABLE))
            msg_u8(b, PB_SEEKABLE, 1);
        if (mask & (1u << PB_APP_BUNDLE))
            msg_str(b, PB_APP_BUNDLE, APP_BUNDLE);
    }
    msg_group_end(b, g);
}

/* Compare the player with what the car was last told and send the
 * difference: everything on a new track, the playback group on a state
 * change, otherwise the position once a second while playing. */
static void now_playing_poll(struct iap2 *s, bool force)
{
    struct iap2_media *m = &s->media;
    bool new_track, changed;

    if (!s->np_active || s->state != IAP2_LINK_UP)
        return;
    if (!force && s->now_ms - s->np_poll_ms < MEDIA_POLL_MS)
        return;
    s->np_poll_ms = s->now_ms;
    iap2_port_get_media(m);

    new_track = force || m->id != s->np_sent.id;
    changed = new_track || m->state != s->np_sent.state ||
              m->shuffle != s->np_sent.shuffle ||
              m->repeat != s->np_sent.repeat ||
              m->queue_index != s->np_sent.queue_index ||
              m->queue_count != s->np_sent.queue_count;

    if (!changed)
    {
        uint32_t expect = s->np_sent.elapsed_ms;
        int32_t drift;
        if (m->state == IAP2_PLAYING)
            expect += s->now_ms - s->np_sent_ms;
        drift = (int32_t)(m->elapsed_ms - expect);
        if (drift > -2000 && drift < 2000 &&
            (m->state != IAP2_PLAYING ||
             s->now_ms - s->np_sent_ms < POSITION_EVERY_MS))
            return;
    }

    if (changed)
        iap2_port_log("now playing: %s \"%s\" / %s (%lu ms, %u of %u)",
                      m->state == IAP2_PLAYING ? "playing" :
                      m->state == IAP2_PAUSED ? "paused" : "stopped",
                      m->title, m->artist, (unsigned long)m->duration_ms,
                      (unsigned)m->queue_index + 1, (unsigned)m->queue_count);

    msg_begin(&txb, MSG_NP_UPDATE);
    if (new_track && m->has_track)
        media_group(&txb, m, s->np_media_mask);
    playback_group(&txb, m, s->np_pb_mask, !changed);
    if (!changed)
    {
        /* Position updates are routine: queue them without logging. */
        if (!txb.ok)
            return;
        put16(txb.buf + 2, txb.used);
        if (!link_send(s, s->ctrl_session, txb.buf, txb.used))
            return;
    }
    else if (!msg_send(s, &txb))
        return;
    s->np_sent = *m;
    s->np_sent_ms = s->now_ms;
}

/* ---- media library (minimal: the current track only) ---- */

static void library_info(struct iap2 *s)
{
    const struct iap2_identity *me = iap2_port_identity();
    int g;
    msg_begin(&txb, MSG_LIB_INFO);
    g = msg_group_begin(&txb, 0);
    msg_str(&txb, 0, me->name);
    msg_str(&txb, 1, LIBRARY_UID);
    msg_u8(&txb, 2, 0);                 /* local device library */
    msg_group_end(&txb, g);
    msg_send(s, &txb);
}

static void library_updates(struct iap2 *s, const uint8_t *p, int len)
{
    const uint8_t *v;
    int n = 0, g;
    uint32_t mask;
    struct iap2_media *m = &s->media;

    v = find_param(p, len, 1, &n);
    if (v && n > 1)
        iap2_port_log("  car has library revision \"%.*s\"", n - 1,
                      (const char *)v);
    v = find_param(p, len, 2, &n);
    mask = id_mask(v, n, 0x0A0FFFFF);

    msg_begin(&txb, MSG_LIB_UPDATE);
    msg_str(&txb, 0, LIBRARY_UID);
    msg_u8(&txb, 8, 0);                 /* not hiding remote items */
    msg_send(s, &txb);
    msg_begin(&txb, MSG_LIB_UPDATE);
    msg_str(&txb, 0, LIBRARY_UID);
    msg_u8(&txb, 9, 1);                 /* "play all songs" capable */
    msg_send(s, &txb);

    iap2_port_get_media(m);
    msg_begin(&txb, MSG_LIB_UPDATE);
    msg_str(&txb, 0, LIBRARY_UID);
    msg_param(&txb, 6, NULL, 0);        /* library reset */
    if (m->has_track)
    {
        g = msg_group_begin(&txb, 2);
        if (mask & (1u << 0))
            msg_u64(&txb, 0, m->id);
        if ((mask & (1u << 1)) && m->title[0])
            msg_str(&txb, 1, m->title);
        if (mask & (1u << 2))
            msg_u8(&txb, 2, 0);
        if ((mask & (1u << 4)) && m->duration_ms)
            msg_u32(&txb, 4, m->duration_ms);
        if ((mask & (1u << 6)) && m->album[0])
            msg_str(&txb, 6, m->album);
        if ((mask & (1u << 12)) && m->artist[0])
            msg_str(&txb, 12, m->artist);
        if ((mask & (1u << 16)) && m->genre[0])
            msg_str(&txb, 16, m->genre);
        msg_group_end(&txb, g);
    }
    msg_str(&txb, 1, "1");              /* revision */
    msg_u8(&txb, 7, 100);               /* sync progress: done */
    msg_send(s, &txb);
}

/* ---- the car's media buttons (accessory HID) ---- */

static void hid_descriptor(struct iap2 *s, const uint8_t *d, int len)
{
    uint32_t page = 0, size = 0, count = 0, report_id = 0, bit = 0;
    uint16_t usages[16];
    int nusages = 0, i = 0;

    s->hid_count = 0;
    s->hid_report_ids = false;
    while (i < len)
    {
        uint8_t prefix = d[i];
        int dlen = prefix & 3;
        uint32_t val = 0;
        if (dlen == 3)
            dlen = 4;
        if (prefix == 0xFE || i + 1 + dlen > len)
            break;
        for (int k = 0; k < dlen; k++)
            val |= (uint32_t)d[i + 1 + k] << (8 * k);
        switch (prefix & 0xFC)
        {
            case 0x04: page = val; break;               /* usage page */
            case 0x74: size = val; break;               /* report size */
            case 0x94: count = val; break;              /* report count */
            case 0x84:                                  /* report id */
                report_id = val;
                s->hid_report_ids = true;
                bit = 0;
                break;
            case 0x08:                                  /* usage */
                if (nusages < 16)
                    usages[nusages++] = (uint16_t)val;
                break;
            case 0x80:                                  /* input */
                for (uint32_t k = 0; k < count; k++)
                {
                    if (!(val & 1) && size == 1 && page == 0x0C &&
                        nusages > 0 && s->hid_count < IAP2_MAX_HID)
                    {
                        int u = (int)k < nusages ? (int)k : nusages - 1;
                        s->hid[s->hid_count].report_id = report_id;
                        s->hid[s->hid_count].bit = bit + k * size;
                        s->hid[s->hid_count].usage = usages[u];
                        s->hid_count++;
                    }
                }
                bit += size * count;
                nusages = 0;
                break;
            case 0xA0: case 0xC0: case 0x90: case 0xB0:  /* collections */
                nusages = 0;
                break;
        }
        i += 1 + dlen;
    }
    for (int k = 0; k < s->hid_count; k++)
        iap2_port_log("  button: report %u bit %u usage %02x",
                      s->hid[k].report_id, s->hid[k].bit, s->hid[k].usage);
    memset(s->hid_last, 0, sizeof(s->hid_last));
}

static const char *usage_name(uint16_t u)
{
    switch (u)
    {
        case 0xB0: return "play";
        case 0xB1: return "pause";
        case 0xB5: return "next";
        case 0xB6: return "previous";
        case 0xB7: return "stop";
        case 0xB9: return "shuffle";
        case 0xBC: return "repeat";
        case 0xCD: return "play/pause";
        default:   return "?";
    }
}

static void hid_report(struct iap2 *s, const uint8_t *r, int len)
{
    uint8_t id = 0;
    if (s->hid_report_ids && len > 0)
    {
        id = *r++;
        len--;
    }
    if (len > (int)sizeof(s->hid_last))
        len = sizeof(s->hid_last);
    for (int k = 0; k < s->hid_count; k++)
    {
        int byte = s->hid[k].bit / 8, sh = s->hid[k].bit % 8;
        bool now, was;
        if (s->hid[k].report_id != id || byte >= len)
            continue;
        now = (r[byte] >> sh) & 1;
        was = (s->hid_last[byte] >> sh) & 1;
        if (now && !was)
        {
            uint16_t u = s->hid[k].usage;
            enum iap2_remote action = IAP2_REMOTE_NONE;
            iap2_port_log("car button: %s", usage_name(u));
            switch (u)
            {
                case 0xB0: action = IAP2_REMOTE_PLAY; break;
                case 0xB1: action = IAP2_REMOTE_PAUSE; break;
                case 0xCD: action = IAP2_REMOTE_PLAY_PAUSE; break;
                case 0xB5: action = IAP2_REMOTE_NEXT; break;
                case 0xB6: action = IAP2_REMOTE_PREV; break;
                case 0xB7: action = IAP2_REMOTE_STOP; break;
                case 0xB9: action = IAP2_REMOTE_SHUFFLE; break;
                case 0xBC: action = IAP2_REMOTE_REPEAT; break;
            }
            if (action != IAP2_REMOTE_NONE)
            {
                iap2_port_remote(action, 0);
                s->np_poll_ms = s->now_ms - MEDIA_POLL_MS + 150;
            }
        }
    }
    memcpy(s->hid_last, r, len);
}

/* ---- dispatch ---- */

static void control_message(struct iap2 *s, const uint8_t *msg, int len)
{
    const uint8_t *params, *v;
    int plen, n = 0;
    uint16_t id;

    if (len < 6 || msg[0] != 0x40 || msg[1] != 0x40 || be16(msg + 2) > len ||
        be16(msg + 2) < 6)
    {
        iap2_port_log_hex("CTRL RX malformed", msg, len);
        return;
    }
    id = be16(msg + 4);
    params = msg + 6;
    plen = be16(msg + 2) - 6;
    if (id != MSG_HID_REPORT)
        iap2_port_log("CTRL RX %04x %s (%d bytes)", id, msg_name(id),
                      plen + 6);

    switch (id)
    {
        case MSG_AUTH_CERT:
            v = find_param(params, plen, 0, &n);
            iap2_port_log("  certificate %d bytes (accepted without checking)",
                          v ? n : 0);
            send_challenge(s, v ? n : 0);
            break;

        case MSG_AUTH_RESPONSE:
            v = find_param(params, plen, 0, &n);
            iap2_port_log("  response %d bytes (accepted without checking)",
                          v ? n : 0);
            if (send_empty(s, MSG_AUTH_SUCCEEDED))
            {
                s->authenticated = true;
                send_empty(s, MSG_START_IDENT);
            }
            break;

        case MSG_IDENT_INFO:
            take_identification(s, params, plen);
            break;

        case MSG_START_POWER:
        {
            uint32_t mask = id_mask(params, plen, 0x73);
            if (!mask)
                mask = 0x73;
            iap2_port_log("  power attributes wanted: %08lx",
                          (unsigned long)mask);
            send_power_update(s, mask);
            break;
        }

        case MSG_POWER_SOURCE:
            v = find_param(params, plen, 0, &n);
            if (v && n == 2)
            {
                s->car_current_ma = be16(v);
                iap2_port_log("  car offers %u mA", s->car_current_ma);
            }
            if (s->identified && car_takes(s, MSG_CARPLAY_AVAIL))
            {
                int g;
                msg_begin(&txb, MSG_CARPLAY_AVAIL);
                g = msg_group_begin(&txb, 0);
                msg_u8(&txb, 0, 0);
                msg_group_end(&txb, g);
                g = msg_group_begin(&txb, 1);
                msg_u8(&txb, 0, 0);
                msg_group_end(&txb, g);
                msg_send(s, &txb);
            }
            break;

        case MSG_START_USB_AUDIO:
            msg_begin(&txb, MSG_USB_AUDIO_INFO);
            msg_u8(&txb, 0, 7);     /* sample rate index 7: 44100 Hz */
            msg_u32(&txb, 1, 0);
            msg_u32(&txb, 2, 0);
            if (msg_send(s, &txb))
            {
                s->usb_audio = true;
                iap2_port_usb_audio(true, 44100);
            }
            break;

        case MSG_STOP_USB_AUDIO:
            if (s->usb_audio)
            {
                s->usb_audio = false;
                iap2_port_usb_audio(false, 0);
            }
            break;

        case MSG_NP_START:
            v = find_param(params, plen, 0, &n);
            s->np_media_mask = id_mask(v, n, DEFAULT_MEDIA_MASK);
            v = find_param(params, plen, 1, &n);
            s->np_pb_mask = id_mask(v, n, DEFAULT_PB_MASK);
            iap2_port_log("  wants media %08lx, playback %08lx",
                          (unsigned long)s->np_media_mask,
                          (unsigned long)s->np_pb_mask);
            s->np_active = true;
            now_playing_poll(s, true);
            break;

        case MSG_NP_STOP:
            s->np_active = false;
            break;

        case MSG_NP_SET:
            v = find_param(params, plen, 0, &n);
            if (v && n == 4)
            {
                uint32_t ms = ((uint32_t)be16(v) << 16) | be16(v + 2);
                iap2_port_log("  seek to %lu ms", (unsigned long)ms);
                iap2_port_remote(IAP2_REMOTE_SEEK, ms);
            }
            else if (plen > 0)
                iap2_port_log_hex("  params", params, plen);
            break;

        case MSG_LIB_START_INFO:
            library_info(s);
            break;

        case MSG_LIB_START_UPDATES:
            library_updates(s, params, plen);
            break;

        case MSG_LIB_STOP_INFO:
        case MSG_LIB_STOP_UPDATES:
            break;

        case MSG_LIB_PLAY_CURRENT:
        case MSG_LIB_PLAY_ITEMS:
        case MSG_LIB_PLAY_COLLECTION:
        case MSG_LIB_PLAY_SPECIAL:
            /* The library holds only the current track, so any of these
             * means "play": resume, or start the current playlist. */
            if (plen > 0)
                iap2_port_log_hex("  params", params, plen);
            iap2_port_remote(IAP2_REMOTE_PLAY, 0);
            s->np_poll_ms = s->now_ms - MEDIA_POLL_MS + 150;
            break;

        case MSG_HID_START:
            v = find_param(params, plen, 4, &n);
            if (v)
                hid_descriptor(s, v, n);
            break;

        case MSG_HID_REPORT:
            v = find_param(params, plen, 1, &n);
            if (v)
                hid_report(s, v, n);
            break;

        case MSG_HID_STOP:
            s->hid_count = 0;
            break;

        default:
            iap2_port_log("  not handled yet");
            if (plen > 0)
                iap2_port_log_hex("  params", params, plen);
            break;
    }
}

/* ------------------------------------------------------------------ */

static void link_reset(struct iap2 *s)
{
    if (s->state != IAP2_LINK_DOWN)
        iap2_port_log("iAP2 link reset");
    s->state = IAP2_LINK_DOWN;
    s->head = 0;
    s->count = 0;
    s->syn_payload_len = 0;
    s->window = 1;
    s->peer_max = 64;
    s->rto_ms = 1000;
    s->max_retrans = 10;
    session_reset(s);
}

void iap2_reset(struct iap2 *s)
{
    link_reset(s);
    s->rx_len = 0;
    s->rx_active = false;
}

void iap2_init(struct iap2 *s)
{
    memset(s, 0, sizeof(*s));
    iap2_reset(s);
}
