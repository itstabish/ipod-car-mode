/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Car mode: the player side of the iAP2 core (what is playing, and the
 * car's playback commands). Called on the "carmode iap2" thread, the same
 * way the iAP1 code calls into playback from its own thread.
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
#include "config.h"
#include "carmode.h"

#ifdef HAVE_CARMODE
#include "system.h"
#include "audio.h"
#include "playlist.h"
#include "settings.h"
#include "metadata.h"
#include "string-extra.h"
#include "iap/iap-core.h"
#include "usbstack/iap2/iap2_core.h"

static void copy_tag(char *dst, size_t size, const char *src)
{
    strlcpy(dst, src ? src : "", size);
}

/* File name without directory and extension, for untagged files. */
static void name_from_path(char *dst, size_t size, const char *path)
{
    const char *base = strrchr(path, '/');
    char *dot;
    strlcpy(dst, base ? base + 1 : path, size);
    dot = strrchr(dst, '.');
    if (dot && dot != dst)
        *dot = '\0';
}

static uint64_t fnv1a64(const char *s)
{
    uint64_t h = 0xcbf29ce484222325ull;
    while (*s)
    {
        h ^= (unsigned char)*s++;
        h *= 0x100000001b3ull;
    }
    return h ? h : 1;
}

void iap2_port_get_media(struct iap2_media *m)
{
    struct mp3entry *id3;
    int amount;

    memset(m, 0, sizeof(*m));
    switch (iap_play_state_byte())
    {
        case 0x01: m->state = IAP2_PLAYING; break;
        case 0x02: m->state = IAP2_PAUSED; break;
        default:   m->state = IAP2_STOPPED; break;
    }
    m->shuffle = global_settings.playlist_shuffle;
    m->repeat = global_settings.repeat_mode == REPEAT_ONE ? 1 :
                global_settings.repeat_mode == REPEAT_ALL ? 2 : 0;

    amount = playlist_amount();
    if (m->state == IAP2_STOPPED || amount <= 0)
        return;

    id3 = audio_current_track();
    if (!id3 || !id3->path[0])
        return;

    m->has_track = true;
    m->id = fnv1a64(id3->path);
    m->duration_ms = id3->length;
    m->elapsed_ms = id3->elapsed;
    m->track_number = id3->tracknum > 0 ? id3->tracknum : 0;
    m->disc_number = id3->discnum > 0 ? id3->discnum : 0;
    copy_tag(m->title, sizeof(m->title), id3->title);
    if (!m->title[0])
        name_from_path(m->title, sizeof(m->title), id3->path);
    copy_tag(m->artist, sizeof(m->artist), id3->artist);
    copy_tag(m->album, sizeof(m->album), id3->album);
    copy_tag(m->album_artist, sizeof(m->album_artist), id3->albumartist);
    copy_tag(m->genre, sizeof(m->genre), id3->genre_string);
    copy_tag(m->composer, sizeof(m->composer), id3->composer);

    m->queue_count = amount;
    m->queue_index = iap_current_track_index();
    if (m->queue_index >= m->queue_count)
        m->queue_index = 0;
}

void iap2_port_remote(enum iap2_remote action, uint32_t arg)
{
    bool playing = iap_play_state_byte() == 0x01;

    switch (action)
    {
        case IAP2_REMOTE_PLAY:
            if (!playing && !iap_play_or_resume())
                carmode_log("  nothing to play (empty playlist)");
            break;
        case IAP2_REMOTE_PAUSE:
            if (playing)
                audio_pause();
            break;
        case IAP2_REMOTE_PLAY_PAUSE:
            if (playing)
                audio_pause();
            else
                iap_play_or_resume();
            break;
        case IAP2_REMOTE_NEXT:
            audio_next();
            break;
        case IAP2_REMOTE_PREV:
        {
            /* Like the iPod: back to the start first, then the previous. */
            struct mp3entry *id3 = audio_current_track();
            if (id3 && id3->elapsed > 3000)
                audio_ff_rewind(0);
            else
                audio_prev();
            break;
        }
        case IAP2_REMOTE_STOP:
            audio_stop();
            break;
        case IAP2_REMOTE_SHUFFLE:
            iap_shuffle_state(!global_settings.playlist_shuffle,
                              IAP_RESTORE_NO);
            break;
        case IAP2_REMOTE_REPEAT:
            iap_repeat_next();
            break;
        case IAP2_REMOTE_SEEK:
            if (iap_play_state_byte() != 0x00)
                audio_ff_rewind(arg);
            break;
        case IAP2_REMOTE_NONE:
            break;
    }
}

#endif /* HAVE_CARMODE */
