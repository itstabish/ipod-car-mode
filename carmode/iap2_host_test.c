/* Host tests for firmware/usbstack/iap2/iap2_core.c: the Car mode protocol
 * core driven by a pretend car, on a computer. No iPod or car needed.
 * Build and run: ./carmode/run-iap2-tests.sh
 * The first inputs are HID reports exactly as a 2024 Audi MIB3 unit sent
 * them. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iap2_core.h"

static int verbose;
static int failures;
static uint32_t now;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

/* ---- port ---- */
static uint8_t reports[256][64];
static int report_lens[256];
static int nreports;

void iap2_port_send_report(const uint8_t *r, int len)
{
    if (nreports < 256)
    {
        memcpy(reports[nreports], r, len);
        report_lens[nreports++] = len;
    }
}
void iap2_port_log(const char *fmt, ...)
{
    va_list ap;
    if (!verbose)
        return;
    va_start(ap, fmt);
    printf("    | ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}
void iap2_port_log_hex(const char *tag, const uint8_t *d, int len)
{
    if (!verbose)
        return;
    printf("    | %s len=%d:", tag, len);
    for (int i = 0; i < len && i < 40; i++)
        printf(" %02x", d[i]);
    printf("\n");
}
uint32_t iap2_port_random(void) { return 0x12345678; }
int iap2_port_battery_percent(void) { return 77; }
bool iap2_port_charging(void) { return true; }
static struct iap2_identity ident = { "Test iPod", "UUID-TEST", "en" };
const struct iap2_identity *iap2_port_identity(void) { return &ident; }
static int audio_started;
static struct iap2_media test_media;
static enum iap2_remote last_remote;
static uint32_t last_remote_arg;
static int remote_count;
void iap2_port_get_media(struct iap2_media *m) { *m = test_media; }
void iap2_port_remote(enum iap2_remote action, uint32_t arg)
{
    last_remote = action;
    last_remote_arg = arg;
    remote_count++;
}
void iap2_port_usb_audio(bool start, uint32_t rate)
{
    audio_started = start ? (int)rate : 0;
}

/* ---- car side: reassemble our IN reports into frames ---- */
struct frame { uint8_t d[4096]; int len; };
static struct frame frames[64];
static int nframes;

static const int in_size[5] = { 0, 12, 14, 20, 63 };

static void collect_frames(void)
{
    static struct frame cur;
    nframes = 0;
    for (int i = 0; i < nreports; i++)
    {
        uint8_t *r = reports[i];
        CHECK(r[0] >= 1 && r[0] <= 4, "bad IN report id %d", r[0]);
        CHECK(report_lens[i] == 1 + in_size[r[0]],
              "report %d length %d, expected %d", r[0], report_lens[i],
              1 + in_size[r[0]]);
        if (!(r[1] & 1))
            cur.len = 0;
        memcpy(cur.d + cur.len, r + 2, report_lens[i] - 2);
        cur.len += report_lens[i] - 2;
        if (!(r[1] & 2))
        {
            /* trim padding using the packet length */
            if (cur.len >= 4 && cur.d[0] == 0xff && cur.d[1] == 0x5a)
                cur.len = (cur.d[2] << 8) | cur.d[3];
            else if (cur.len >= 6 && cur.d[0] == 0xff && cur.d[1] == 0x55)
                cur.len = 6;
            frames[nframes++] = cur;
        }
    }
    nreports = 0;
}

static uint8_t sum(const uint8_t *p, int n)
{
    uint8_t s = 0;
    while (n--)
        s += *p++;
    return s;
}

static void check_packet(const struct frame *f)
{
    CHECK(f->len >= 9, "short packet");
    CHECK(sum(f->d, 9) == 0, "header checksum");
    if (f->len > 9)
        CHECK(sum(f->d + 9, f->len - 9) == 0, "payload checksum");
}

static int msg_id(const struct frame *f)
{
    if (f->len < 9 + 6 + 1 || f->d[9] != 0x40 || f->d[10] != 0x40)
        return -1;
    return (f->d[13] << 8) | f->d[14];
}

/* ---- car side: send packets as OUT reports (report 9, 63 bytes) ---- */
static struct iap2 dev;
static uint8_t car_seq = 2, car_ack;

static void car_send_raw(const uint8_t *pkt, int len, int report_id, int size)
{
    int off = 0;
    uint8_t r[64];
    while (off < len)
    {
        int chunk = len - off > size - 1 ? size - 1 : len - off;
        r[0] = report_id;
        r[1] = (off ? 1 : 0) | (off + chunk < len ? 2 : 0);
        memcpy(r + 2, pkt + off, chunk);
        /* the Audi sends unpadded short reports */
        iap2_rx_report(&dev, r, 2 + chunk, now);
        off += chunk;
    }
}

static void car_packet(uint8_t ctl, uint8_t session, const uint8_t *payload,
                       int plen)
{
    uint8_t p[4200];
    int len = 9 + (plen ? plen + 1 : 0);
    if (plen)
        car_seq++;
    p[0] = 0xff; p[1] = 0x5a; p[2] = len >> 8; p[3] = len & 0xff;
    p[4] = ctl; p[5] = car_seq; p[6] = car_ack; p[7] = session;
    p[8] = (uint8_t)(0x100 - sum(p, 8));
    if (plen)
    {
        memcpy(p + 9, payload, plen);
        p[9 + plen] = (uint8_t)(0x100 - sum(payload, plen));
    }
    car_send_raw(p, len, 9, 63);
}

static void car_ctrl(uint16_t id, const uint8_t *params, int plen)
{
    uint8_t m[4096];
    int len = 6 + plen;
    m[0] = 0x40; m[1] = 0x40; m[2] = len >> 8; m[3] = len & 0xff;
    m[4] = id >> 8; m[5] = id & 0xff;
    memcpy(m + 6, params, plen);
    car_packet(0x40, 1, m, len);
}

static int param(uint8_t *out, uint16_t id, const void *d, int len)
{
    out[0] = (4 + len) >> 8; out[1] = (4 + len) & 0xff;
    out[2] = id >> 8; out[3] = id & 0xff;
    memcpy(out + 4, d, len);
    return 4 + len;
}

/* After every car data packet the device must ACK it, then may send data. */
static void expect_ack_then(const char *what, int n_msgs, const int *ids)
{
    collect_frames();
    CHECK(nframes == 1 + n_msgs, "%s: %d frames, expected %d", what, nframes,
          1 + n_msgs);
    if (nframes < 1)
        return;
    check_packet(&frames[0]);
    CHECK(frames[0].len == 9 && frames[0].d[4] == 0x40 &&
          frames[0].d[6] == car_seq, "%s: first frame is not a bare ACK of %u",
          what, car_seq);
    for (int i = 0; i < n_msgs && i + 1 < nframes; i++)
    {
        check_packet(&frames[i + 1]);
        CHECK(msg_id(&frames[i + 1]) == ids[i], "%s: message %d is %04x, "
              "expected %04x", what, i, msg_id(&frames[i + 1]), ids[i]);
        CHECK(frames[i + 1].d[7] == 1, "%s: not on control session", what);
    }
    if (nframes > 1)
        car_ack = frames[nframes - 1].d[5];
}

static int find_bytes(const struct frame *f, const void *needle, int n)
{
    for (int i = 0; i + n <= f->len; i++)
        if (!memcmp(f->d + i, needle, n))
            return 1;
    return 0;
}

static void car_ack_all(void)
{
    car_ack = dev.my_seq;
    car_packet(0x40, 0, NULL, 0);
    collect_frames();
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    iap2_init(&dev);

    /* 1. the Audi's iAP2 detect, report 6 */
    static const uint8_t detect[] = { 0x06, 0x00, 0xff, 0x55, 0x02, 0x00,
                                      0xee, 0x10 };
    iap2_rx_report(&dev, detect, sizeof(detect), now);
    collect_frames();
    CHECK(nframes == 1 && frames[0].len == 6 &&
          !memcmp(frames[0].d, detect + 2, 6), "detect not echoed");
    printf("ok   detect echoed\n");

    /* 2. the Audi's SYN, report 9, byte for byte from the car log */
    static const uint8_t syn[] = { 0x09, 0x00, 0xff, 0x5a, 0x00, 0x1a, 0x80,
        0x02, 0x00, 0x00, 0x0b, 0x01, 0x05, 0x10, 0x00, 0x07, 0xd0, 0x00,
        0x64, 0x1e, 0x03, 0x01, 0x00, 0x01, 0x02, 0x02, 0x01, 0x87 };
    iap2_rx_report(&dev, syn, sizeof(syn), now);
    collect_frames();
    CHECK(nframes == 1, "no SYN+ACK");
    check_packet(&frames[0]);
    CHECK(frames[0].d[4] == 0xC0, "SYN+ACK control %02x", frames[0].d[4]);
    CHECK(frames[0].d[6] == 0x02, "SYN+ACK acks %u, car SYN seq was 2",
          frames[0].d[6]);
    CHECK(frames[0].len == 26 &&
          !memcmp(frames[0].d + 9, syn + 11, 16), "SYN+ACK parameters "
          "differ from the car's");
    uint8_t our_syn = frames[0].d[5];
    printf("ok   SYN answered with SYN+ACK (seq %u)\n", our_syn);

    /* 3. car ACKs our SYN+ACK: link up, device asks for the certificate */
    car_ack = our_syn;
    car_packet(0x40, 0, NULL, 0);
    collect_frames();
    CHECK(dev.state == IAP2_LINK_UP, "link not up");
    CHECK(nframes == 1 && msg_id(&frames[0]) == 0xAA00,
          "no RequestAuthenticationCertificate");
    if (nframes)
    {
        check_packet(&frames[0]);
        CHECK(frames[0].d[5] == (uint8_t)(our_syn + 1), "first data seq");
        CHECK(frames[0].d[6] == 2, "first data ack");
        car_ack = frames[0].d[5];
    }
    printf("ok   link up, RequestAuthenticationCertificate sent\n");

    /* 4. 900-byte certificate over many reports -> 20-byte challenge */
    {
        uint8_t params[1000], cert[900];
        for (int i = 0; i < 900; i++)
            cert[i] = (uint8_t)(i * 7 + 0x55);
        int n = param(params, 0, cert, 900);
        car_ctrl(0xAA01, params, n);
        int ids[] = { 0xAA02 };
        expect_ack_then("certificate", 1, ids);
        if (nframes == 2)
            CHECK(frames[1].len == 9 + 6 + 4 + 20 + 1,
                  "challenge length %d", frames[1].len);
    }
    printf("ok   certificate reassembled, challenge requested\n");

    /* 5. challenge response -> AuthenticationSucceeded, StartIdentification */
    {
        uint8_t params[200], sig[128];
        memset(sig, 0xA5, sizeof(sig));
        int n = param(params, 0, sig, sizeof(sig));
        car_ctrl(0xAA03, params, n);
        int ids[] = { 0xAA05, 0x1D00 };
        expect_ack_then("auth response", 2, ids);
    }
    printf("ok   authentication succeeded, identification started\n");

    /* 6. identification -> accepted, then UUID / language / name */
    {
        uint8_t params[400];
        int n = 0;
        uint8_t recv[] = { 0x4E, 0x09, 0x4E, 0x0A, 0x4E, 0x0C, 0xAE, 0x01 };
        n += param(params + n, 0, "Audi MMI", 9);
        n += param(params + n, 1, "MIB3", 5);
        n += param(params + n, 2, "Audi", 5);
        n += param(params + n, 7, recv, sizeof(recv));
        car_ctrl(0x1D01, params, n);
        int ids[] = { 0x1D02, 0x4E0C, 0x4E0A, 0x4E09 };
        expect_ack_then("identification", 4, ids);
        CHECK(dev.identified, "not identified");
    }
    printf("ok   identification accepted, device info sent\n");

    /* the car acknowledges everything we sent so far */
    car_packet(0x40, 0, NULL, 0);
    collect_frames();
    CHECK(nframes == 0, "unexpected frames after ACK");
    CHECK(dev.count == 0, "%d packets still unacknowledged", dev.count);

    /* 7. power updates */
    {
        uint8_t params[40];
        int n = 0;
        n += param(params + n, 0, "", 0);
        n += param(params + n, 6, "", 0);
        car_ctrl(0xAE00, params, n);
        int ids[] = { 0xAE01 };
        expect_ack_then("power", 1, ids);
        if (nframes == 2)
            CHECK(frames[1].len == 9 + 6 + 6 + 6 + 1, "power update length %d",
                  frames[1].len);
    }
    printf("ok   power update\n");

    /* 8. USB audio start -> 44.1 kHz information */
    car_ctrl(0xDA00, NULL, 0);
    {
        int ids[] = { 0xDA01 };
        expect_ack_then("usb audio", 1, ids);
        CHECK(audio_started == 44100, "audio hook not called");
    }
    printf("ok   USB audio information (44.1 kHz)\n");

    /* 9. retransmission when the car does not ACK */
    now += 1000;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 0, "resent too early");
    now += 1100;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 1 && msg_id(&frames[0]) == 0xDA01, "expected 1 resend (DA01), got %d", nframes);
    printf("ok   retransmission after the car's 2000 ms timeout\n");

    /* 10. duplicate packet is re-acknowledged, not processed twice */
    car_seq--;
    car_ctrl(0xDA00, NULL, 0);
    collect_frames();
    CHECK(nframes == 1 && frames[0].len == 9, "duplicate not just ACKed");
    printf("ok   duplicate packet ignored and re-acknowledged\n");

    /* 11. a long message from us is split over report 4 fragments */
    {
        static char longname[150];
        uint8_t params[64];
        uint8_t recv[] = { 0x4E, 0x09 };
        int n = 0, lcbs = 0;
        memset(longname, 'x', sizeof(longname) - 1);
        ident.name = longname;
        n += param(params + n, 7, recv, sizeof(recv));
        car_ack = dev.my_seq;
        car_packet(0x40, 0, NULL, 0);
        collect_frames();
        car_ctrl(0x1D01, params, n);
        for (int i = 0; i < nreports; i++)
            if (reports[i][1] != 0)
            {
                lcbs |= 1 << reports[i][1];
                CHECK(reports[i][0] == 4, "fragment in report %d",
                      reports[i][0]);
            }
        CHECK(lcbs == ((1 << 1) | (1 << 2) | (1 << 3)),
              "fragments did not use first/middle/last (mask %x)", lcbs);
        int ids[] = { 0x1D02, 0x4E09 };
        expect_ack_then("long name", 2, ids);
        if (nframes == 3)
            CHECK(frames[2].len == 9 + 6 + 4 + 150 + 1, "long frame %d",
                  frames[2].len);
    }
    printf("ok   long message fragmented and reassembled\n");

    /* ---- M3: now playing, library, car buttons ---- */
    car_ack_all();
    test_media = (struct iap2_media){ .has_track = true, .state = IAP2_PLAYING,
        .id = 0x1122334455667788ull, .duration_ms = 200000, .elapsed_ms = 5000,
        .queue_index = 2, .queue_count = 10 };
    strcpy(test_media.title, "Test Song");
    strcpy(test_media.artist, "Test Artist");
    strcpy(test_media.album, "Test Album");

    /* 13. StartNowPlayingUpdates as the Audi asks for it */
    {
        uint8_t params[200], g0[64], g1[128];
        static const uint8_t mi[] = { 0x00, 0x01, 0x04, 0x06, 0x0c, 0x10,
                                      0x1b, 0x1a };
        static const uint8_t pb[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 0x0c, 0x0d,
                                      0x0e, 0x10 };
        int n0 = 0, n1 = 0, n = 0;
        for (unsigned i = 0; i < sizeof(mi); i++)
            n0 += param(g0 + n0, mi[i], "", 0);
        for (unsigned i = 0; i < sizeof(pb); i++)
            n1 += param(g1 + n1, pb[i], "", 0);
        n += param(params + n, 0, g0, n0);
        n += param(params + n, 1, g1, n1);
        car_ctrl(0x5000, params, n);
        int ids[] = { 0x5001 };
        expect_ack_then("now playing", 1, ids);
        if (nframes == 2)
        {
            CHECK(find_bytes(&frames[1], "Test Song", 10), "no title");
            CHECK(find_bytes(&frames[1], "Test Artist", 12), "no artist");
            CHECK(find_bytes(&frames[1], "com.apple.Music", 16), "no bundle");
            CHECK(!find_bytes(&frames[1], "\x00\x05\x00\x1a", 4),
                  "artwork sent without a file session");
        }
    }
    printf("ok   now playing answered (title, artist, playback state)\n");

    /* 14. position update once a second while playing */
    car_ack_all();
    now += 600;
    test_media.elapsed_ms += 600;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 0, "position sent too soon");
    now += 600;
    test_media.elapsed_ms += 600;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 1 && msg_id(&frames[0]) == 0x5001 && frames[0].len < 40,
          "expected a short position update, got %d frames", nframes);
    printf("ok   position updates while playing\n");

    /* 15. new track: full update */
    car_ack_all();
    test_media.id++;
    strcpy(test_media.title, "Second Song");
    test_media.elapsed_ms = 0;
    now += 600;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 1 && find_bytes(&frames[0], "Second Song", 12),
          "no full update on track change");
    printf("ok   track change sends the new title\n");

    /* 16. paused: no position spam */
    car_ack_all();
    test_media.state = IAP2_PAUSED;
    now += 600;
    iap2_tick(&dev, now);
    collect_frames();
    CHECK(nframes == 1, "pause not reported");
    car_ack_all();
    for (int i = 0; i < 5; i++)
    {
        now += 600;
        iap2_tick(&dev, now);
    }
    collect_frames();
    CHECK(nframes == 0, "updates while paused: %d", nframes);
    printf("ok   pause reported once, then quiet\n");

    /* 17. media library */
    car_ctrl(0x4C00, NULL, 0);
    {
        int ids[] = { 0x4C01 };
        expect_ack_then("library info", 1, ids);
    }
    car_ack_all();
    {
        uint8_t params[100], g[40];
        int n = 0, gn = 0;
        n += param(params + n, 0, "ROCKPOD-LIBRARY-1", 18);
        for (int i = 0; i < 8; i++)
            gn += param(g + gn, i, "", 0);
        n += param(params + n, 2, g, gn);
        car_ctrl(0x4C03, params, n);
        int ids[] = { 0x4C04, 0x4C04, 0x4C04 };
        expect_ack_then("library updates", 3, ids);
        if (nframes == 4)
            CHECK(find_bytes(&frames[3], "Second Song", 12),
                  "library item missing");
    }
    printf("ok   library information and one-track library\n");

    /* 18. the Audi's media buttons (descriptor bytes from the car log) */
    car_ack_all();
    {
        static const uint8_t desc[] = { 0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01,
            0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x06, 0x09, 0xb0, 0x09,
            0xb1, 0x09, 0xb5, 0x09, 0xb6, 0x09, 0xb9, 0x09, 0xbc, 0x81, 0x02,
            0x75, 0x01, 0x95, 0x02, 0x81, 0x03, 0xc0 };
        uint8_t params[80];
        int n = 0;
        n += param(params + n, 0, "\x00\x01", 2);
        n += param(params + n, 1, "\x00\x63", 2);
        n += param(params + n, 2, "\x00\x63", 2);
        n += param(params + n, 4, desc, sizeof(desc));
        car_ctrl(0x6800, params, n);
        expect_ack_then("start hid", 0, NULL);
        CHECK(dev.hid_count == 6, "parsed %d buttons, expected 6",
              dev.hid_count);

        uint8_t rp[20];
        remote_count = 0;
        n = param(rp, 0, "\x00\x01", 2);
        n += param(rp + n, 1, "\x04", 1);          /* next pressed */
        car_ctrl(0x6802, rp, n);
        collect_frames();
        CHECK(remote_count == 1 && last_remote == IAP2_REMOTE_NEXT,
              "next not dispatched");
        car_ctrl(0x6802, rp, n);                    /* still held */
        collect_frames();
        CHECK(remote_count == 1, "held button repeated");
        n = param(rp, 0, "\x00\x01", 2);
        n += param(rp + n, 1, "\x00", 1);          /* released */
        car_ctrl(0x6802, rp, n);
        n = param(rp, 0, "\x00\x01", 2);
        n += param(rp + n, 1, "\x08", 1);          /* previous */
        car_ctrl(0x6802, rp, n);
        n = param(rp, 0, "\x00\x01", 2);
        n += param(rp + n, 1, "\x01", 1);          /* play */
        car_ctrl(0x6802, rp, n);
        collect_frames();
        CHECK(remote_count == 3 && last_remote == IAP2_REMOTE_PLAY,
              "previous/play not dispatched (%d)", remote_count);
    }
    printf("ok   steering-wheel buttons decoded (next, previous, play)\n");

    /* 19. seek from the car */
    {
        uint8_t rp[20];
        int n = param(rp, 0, "\x00\x01\xd4\xc0", 4);   /* 120000 ms */
        car_ctrl(0x5003, rp, n);
        collect_frames();
        CHECK(last_remote == IAP2_REMOTE_SEEK && last_remote_arg == 120000,
              "seek not dispatched");
    }
    printf("ok   seek\n");

    /* 20. play command from the library */
    car_ctrl(0x4C07, NULL, 0);
    collect_frames();
    CHECK(last_remote == IAP2_REMOTE_PLAY, "library play not dispatched");
    printf("ok   library play command\n");

    /* 12. RST drops the link */
    car_packet(0x10, 0, NULL, 0);
    CHECK(dev.state == IAP2_LINK_DOWN, "RST ignored");
    printf("ok   RST resets the link\n");

    printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures != 0;
}
