/*
 * dvr — records the receiver while the DVR records, to a WAV file that begins with the video.
 *
 * The hook (ui/hook.c) starts this program when the DVR starts and sends it DJI's events. "Recording"
 * comes up to 1.9 s before the video's first frame (measured), so the beginning is taken from the DVR's
 * own time, which DJI tells every 0.5 s: the median of "now minus that time".
 *
 * Sound is placed by the clock: what is missing while the receiver is away is silence. The file is
 * written as it comes, from before the beginning; at the end a JUNK chunk, which players skip,
 * covers what lies before it, so nothing has to be moved.
 *
 * It goes to /data first, as the DVR is writing to the card, and is copied next to the video after.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>

#include "dvr.h"
#include "event.h"
#include "pcm.h"
#include "wav.h"

#define LOG "mictest.dvr"
#define TIMES_MAX 16384
#define BODY 52                  /* RIFF, fmt, JUNK header, data header: then samples, 16-bit mono */
#define CHUNK 4800               /* frames */
#define RATE_PULLED (TG_MIC_RATE / 1000 * 1001)

static int64_t mono_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static struct {
    int out, pcm, channels, bytes;
    int64_t origin;              /* when the file's first sample is */
    int64_t stop;                /* when the DVR was told to stop */
    int64_t frames, heard;       /* in the file; of those from the receiver */
    int64_t retry;
    int fresh, gaps, peak;       /* fresh: the next sound is placed by the clock */
    int write_err;
    int ntimes;
} D = { .out = -1, .pcm = -1 };
static double g_times[TIMES_MAX];   /* s after origin when the DVR's time was 0, one per message */

static int64_t frame_at(int64_t ns) { return (ns - D.origin) / 1000 * TG_MIC_RATE / 1000000; }

static void put(const int16_t *s, size_t n) {
    const char *p = (const char *)s;
    size_t left = n * 2;
    while (left && !D.write_err) {
        ssize_t w = write(D.out, p, left);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { D.write_err = w ? errno : ENOSPC; return; }
        p += w;
        left -= (size_t)w;
    }
    D.frames += (int64_t)n;
}

static void silence_to(int64_t frame) {
    static const int16_t zero[CHUNK];
    while (D.frames < frame && !D.write_err) {
        const int64_t n = frame - D.frames;
        put(zero, n > CHUNK ? CHUNK : (size_t)n);
    }
}

static void pcm_drop(void) {
    if (D.pcm >= 0) close(D.pcm);
    D.pcm = -1;
    D.fresh = 1;
    D.retry = mono_ns() + TG_DVR_RETRY_MS * 1000000LL;
}

static void pcm_try(void) {
    char id[32];
    const char *step = "";
    const int card = find_card(id, sizeof id);
    D.retry = mono_ns() + TG_DVR_RETRY_MS * 1000000LL;
    if (card < 0) return;
    D.pcm = pcm_open(card, &D.channels, &D.bytes, &step);
    D.fresh = 1;
    if (D.pcm >= 0) tgc_log('I', LOG, "receiver %s, card %d, %d channels, %d bits", id, card, D.channels, D.bytes * 8);
    else tgc_log('W', LOG, "receiver %s: %s: %s", id, step, strerror(errno));
}

static void pcm_take(void) {
    static uint8_t raw[CHUNK * 6];
    int16_t mono[CHUNK];
    const size_t fb = (size_t)(D.channels * D.bytes);
    for (;;) {
        const ssize_t got = read(D.pcm, raw, CHUNK * fb);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0 && errno == EPIPE) {                /* overrun: what was lost becomes silence */
            D.gaps++;
            D.fresh = 1;
            if (D.gaps % 20 == 0 || ioctl(D.pcm, SNDRV_PCM_IOCTL_PREPARE) < 0) { pcm_drop(); return; }
            continue;
        }
        if (got < 0 && errno != EAGAIN) {
            tgc_log('W', LOG, "the receiver went away: %s", strerror(errno));
            if (!D.fresh) D.gaps++;                     /* one that came back without a sound is the same gap */
            pcm_drop();
            return;
        }
        if (got <= 0) return;
        const size_t n = (size_t)got / fb;
        if (D.fresh) { silence_to(frame_at(mono_ns()) - (int64_t)n); D.fresh = 0; }
        for (size_t i = 0; i < n; i++) {
            double v = 0;
            for (int c = 0; c < D.channels; c++) v += wav_sample(raw + i * fb + (size_t)(c * D.bytes), D.bytes);
            const long s = lrint(v / D.channels * 32767);
            mono[i] = (int16_t)s;
            if (labs(s) > D.peak) D.peak = (int)labs(s);
        }
        put(mono, n);
        D.heard += (int64_t)n;
        if (n < CHUNK) return;
    }
}

static int by_value(const void *a, const void *b) { return (*(const double *)a > *(const double *)b) - (*(const double *)a < *(const double *)b); }

static double median(const double *v, int n) {
    static double t[TIMES_MAX];
    memcpy(t, v, (size_t)n * sizeof *t);
    qsort(t, (size_t)n, sizeof *t, by_value);
    return n % 2 ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) / 2;
}

/* The chunks in front of the sound: `skip` frames of the file lie before the beginning */
static int finish_header(int64_t skip, uint32_t rate) {
    uint8_t h[44], d[8];
    const uint32_t data = (uint32_t)((D.frames - skip) * 2), junk = (uint32_t)(skip * 2);
    wav_header(h, rate, 1, 2, data);
    wav_le(h + 4, (uint32_t)(BODY - 8 + D.frames * 2), 4);
    memcpy(h + 36, "JUNK", 4);
    wav_le(h + 40, junk, 4);
    memcpy(d, "data", 4);
    wav_le(d + 4, data, 4);
    if (pwrite(D.out, d, sizeof d, BODY - 8 + skip * 2) != sizeof d || pwrite(D.out, h, sizeof h, 0) != sizeof h) return -1;
    return fsync(D.out);
}

/* The DVR's newest video, the highest number in the last folder: its folder and name without .MOV */
static int newest_video(char *dir, size_t dn, char *stem, size_t sn) {
    char top[TGC_PATH_MAX], sub[TGC_PATH_MAX + 64], best[64] = "";
    tgc_path(top, sizeof top, TG_DVR_SD_DIR "/DCIM");
    DIR *t = opendir(top);
    if (!t) return -1;
    stem[0] = 0;
    for (struct dirent *e; (e = readdir(t));) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 60) continue;
        snprintf(sub, sizeof sub, "%s/%.60s", top, e->d_name);
        DIR *s = opendir(sub);
        if (!s) continue;
        char last[32] = "";
        for (struct dirent *f; (f = readdir(s));) {
            int no, end = 0;
            if (sscanf(f->d_name, "DJI_%4d.%*1[Mm]%*1[Oo]%*1[Vv]%n", &no, &end) < 1 || !end || f->d_name[end]) continue;
            if (strncmp(f->d_name, last, 8) > 0) snprintf(last, sizeof last, "%.8s", f->d_name);
        }
        closedir(s);
        if (last[0] && strcmp(e->d_name, best) > 0) {
            snprintf(best, sizeof best, "%.60s", e->d_name);
            snprintf(dir, dn, "%s", sub);
            snprintf(stem, sn, "%s", last);
        }
    }
    closedir(t);
    return stem[0] ? 0 : -1;
}

static uint64_t be(const uint8_t *p, int n) {
    uint64_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

/* A video's length by its own header (moov/mvhd), in s; 0: not told */
static double video_seconds(const char *path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    uint8_t h[16], m[40];
    double s = 0;
    if (fd < 0) return 0;
    for (off_t at = 0; pread(fd, h, 8, at) == 8;) {
        uint64_t n = be(h, 4);
        if (!memcmp(h + 4, "moov", 4)) {
            if (pread(fd, m, sizeof m, at + 8) != sizeof m || memcmp(m + 4, "mvhd", 4)) break;
            const int wide = m[8] == 1;
            const uint64_t scale = be(m + (wide ? 28 : 20), 4), length = wide ? be(m + 32, 8) : be(m + 24, 4);
            if (scale) s = (double)length / (double)scale;
            break;
        }
        if (n == 1) { if (pread(fd, h + 8, 8, at + 8) != 8) break; n = be(h + 8, 8); }
        if (n < 8 || n > INT64_MAX / 2) break;
        at += (off_t)n;
    }
    close(fd);
    return s;
}

/* The same once nobody changes it any more: the analog mod corrects its recordings after the stop */
static double settled_seconds(const char *path) {
    const int64_t end = mono_ns() + TG_DVR_LENGTH_WAIT_MS * 1000000LL;
    double s = video_seconds(path);
    for (int64_t since = mono_ns(); mono_ns() < end && mono_ns() - since < TG_DVR_LENGTH_STILL_MS * 1000000LL;) {
        poll(NULL, 0, 200);
        const double now = video_seconds(path);
        if (now != s) { s = now; since = mono_ns(); }
    }
    return s;
}

/*
 * The rate the sound must be played at to stay with the video. DJI writes some videos as exactly 30 (or 60)
 * frames/s that were taken at 29.97: they play 0.1 % too fast, 0.3 s in 5 minutes. Others say 59.94 and are
 * right, so the length decides, not the frame rate. 0: it fits neither.
 */
static uint32_t matching_rate(double real, double video) {
    const double extra = TG_DVR_VIDEO_EXTRA_MS / 1000.0, same = fabs(video - extra - real), pulled = fabs(video - extra - real / 1.001);
    if (fmin(same, pulled) > TG_DVR_VIDEO_FIT_MS / 1000.0) return 0;
    return pulled < same ? RATE_PULLED : TG_MIC_RATE;
}

static int copy_to(const char *from, const char *to) {
    char tmp[TGC_PATH_MAX];
    if (tgc_exists(to)) { errno = EEXIST; return -1; }
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.part", to) >= sizeof tmp) { errno = ENAMETOOLONG; return -1; }
    const int in = open(from, O_RDONLY | O_CLOEXEC), out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    static char b[1 << 18];
    ssize_t n = -1;
    int ok = in >= 0 && out >= 0;
    while (ok && (n = read(in, b, sizeof b)) > 0)
        for (ssize_t at = 0; ok && at < n;) {
            const ssize_t w = write(out, b + at, (size_t)(n - at));
            if (w <= 0) { if (!w) errno = ENOSPC; ok = 0; } else at += w;
        }
    ok = ok && n == 0 && fsync(out) == 0;
    const int err = errno;
    if (in >= 0) close(in);
    if (out >= 0) close(out);
    if (ok && rename(tmp, to) == 0) return 0;
    const int why = ok ? errno : err;
    if (out >= 0) unlink(tmp);
    errno = why;
    return -1;
}

static const char *data_dir(void) {
    const char *d = getenv("TG_DATA_DIR");
    return d && *d ? d : ".";
}

static void last_path(char *p, size_t n) { tgc_join(p, n, data_dir(), "last-dvr.txt"); }

void dvr_last(char *out, size_t n) {
    char p[TGC_PATH_MAX];
    last_path(p, sizeof p);
    if (tgc_read(p, out, n) <= 0) snprintf(out, n, "None yet");
}

void dvr_sd_text(char *out, size_t n) {
    static int64_t next;
    static char text[96];
    if (tgc_mono_ms() >= next) {
        char p[TGC_PATH_MAX], f[TGC_PATH_MAX + 32];
        struct statvfs v;
        struct stat a, b;
        next = tgc_mono_ms() + 5000;
        tgc_path(p, sizeof p, TG_DVR_SD_DIR);
        snprintf(f, sizeof f, "%s/..", p);
#ifdef TG_HOST
        const int there = stat(p, &a) == 0 && stat(f, &b) == 0;
#else
        const int there = stat(p, &a) == 0 && stat(f, &b) == 0 && a.st_dev != b.st_dev;
#endif
        if (!there) snprintf(text, sizeof text, "No SD card: files stay on the goggles");
        else {
            snprintf(f, sizeof f, "%s/.mictest_%d", p, (int)getpid());
            const int fd = open(f, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
            if (fd < 0) snprintf(text, sizeof text, "SD card: can't write (%s)", strerror(errno));
            else {
                close(fd);
                unlink(f);
                snprintf(text, sizeof text, "SD card: can write, %.1f GB free",
                         statvfs(p, &v) ? 0 : (double)v.f_bavail * (double)v.f_frsize / 1e9);
            }
        }
        static char was[96];
        if (strcmp(was, text)) { tgc_log('I', LOG, "%s", text); snprintf(was, sizeof was, "%s", text); }
    }
    snprintf(out, n, "%s", text);
}

static void result(const char *l1, const char *l2, const char *l3) {
    char p[TGC_PATH_MAX], t[600];
    last_path(p, sizeof p);
    snprintf(t, sizeof t, "%s\n%s\n%s\n", l1, l2, l3);
    tgc_write_str(p, t);
    tgc_log('I', LOG, "%s; %s; %s", l1, l2, l3);
}

static void save(const char *part, const char *why) {
    char level[48], l1[160], l2[160], l3[200], dir[TGC_PATH_MAX + 64], stem[40], name[64], to[2 * TGC_PATH_MAX];
    double zero = (double)TG_DVR_PAD_MS / 1000;
    if (D.ntimes) zero = median(g_times, D.ntimes);
    const double begin = zero - TG_DVR_VIDEO_LATE_MS / 1000.0;     /* the sound of the first picture */
    int64_t skip = llrint(begin * TG_MIC_RATE);
    const double late = skip < 0 ? -begin : 0;           /* the DVR ran long before us */
    if (skip < 0) skip = 0;
    if (!D.heard || skip >= D.frames) {
        unlink(part);
        result("Nothing recorded", D.heard ? "The DVR stopped at once" : "No receiver, or no sound from it", why);
        return;
    }
    const int video = newest_video(dir, sizeof dir, stem, sizeof stem) == 0;
    uint32_t rate = 0;
    if (video && D.ntimes && D.stop) {
        snprintf(to, sizeof to, "%s/%s.MOV", dir, stem);
        const double real = (double)(D.stop - D.origin) / 1e9 - zero, length = settled_seconds(to);
        rate = matching_rate(real, length);
        tgc_log('I', LOG, "%s: %.3f s, recorded in %.3f s: sound at %u Hz", stem, length, real, rate ? rate : TG_MIC_RATE);
    }
    const char *speed = !rate ? "speed not checked" : rate == TG_MIC_RATE ? "speed as recorded" : "speed +0.1 % as the video";
    if (!rate) rate = TG_MIC_RATE;
    if (finish_header(skip, rate) < 0 && !D.write_err) D.write_err = errno;
    snprintf(l1, sizeof l1, "%.1f s, %s, %d gaps%s%s", (double)(D.frames - skip) / rate,
             wav_level(level, sizeof level, D.peak / 32767.0), D.gaps, *why ? ", " : "", why);
    if (!D.ntimes) snprintf(l2, sizeof l2, "Not aligned: the DVR told no time");
    else if (late > 0) snprintf(l2, sizeof l2, "Begins %.2f s after the video, %s", late, speed);
    else snprintf(l2, sizeof l2, "Aligned: the video began %+.2f s after the start, %s", zero - TG_DVR_PAD_MS / 1000.0, speed);
    if (D.write_err) snprintf(l3, sizeof l3, "Incomplete: %s", strerror(D.write_err));
    if (video) {
        snprintf(to, sizeof to, "%s/%s.WAV", dir, stem);
        if (copy_to(part, to) == 0) {
            unlink(part);
            if (!D.write_err) snprintf(l3, sizeof l3, "Saved on the SD card as %s.WAV", stem);
            result(l1, l2, l3);
            return;
        }
        tgc_log('W', LOG, "not on the SD card: %s: %s", to, strerror(errno));
    }
    const int err = errno;
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(name, sizeof name, "dvr-%Y%m%d-%H%M%S", &tm);
    snprintf(to, sizeof to, "%s/%s%s%s.WAV", data_dir(), name, video ? "-" : "", video ? stem : "");
    if (rename(part, to) < 0) snprintf(to, sizeof to, "%s", part);
    if (!D.write_err) snprintf(l3, sizeof l3, "Kept on the goggles as %s%s%s%s", strrchr(to, '/') + 1, video ? " (SD card: " : "", video ? strerror(err) : "", video ? ")" : "");
    result(l1, l2, l3);
}

/* 1: an event read; 0: none now; -1: the other end is gone */
static int next_event(event_t *e) {
    static uint8_t b[sizeof *e];
    static size_t have;
    while (have < sizeof b) {
        const ssize_t n = read(0, b + have, sizeof b - have);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return errno == EAGAIN ? 0 : -1;
        if (!n) return -1;
        have += (size_t)n;
    }
    memcpy(e, b, sizeof *e);
    have = 0;
    return 1;
}

int dvr_record(void) {
    char part[TGC_PATH_MAX], name[48];
    event_t e;
    const char *why = "";
    signal(SIGPIPE, SIG_IGN);
    tgc_mkdirs(data_dir(), 0755);
    snprintf(name, sizeof name, "dvr-%d.part", (int)getpid());
    tgc_join(part, sizeof part, data_dir(), name);
    if (read(0, &e, sizeof e) != sizeof e || e.kind != EV_START) return 2;
    fcntl(0, F_SETFL, O_NONBLOCK);
    D.out = open(part, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (D.out < 0 || lseek(D.out, BODY, SEEK_SET) < 0) { tgc_log('E', LOG, "%s: %s", part, strerror(errno)); return 1; }
    D.origin = e.mono_ns - TG_DVR_PAD_MS * 1000000LL;
    tgc_log('I', LOG, "the DVR starts");
    int64_t stop = 0, space = 0;
    while (!stop) {
        if (D.pcm < 0 && mono_ns() >= D.retry) pcm_try();
        if (D.pcm >= 0) pcm_take();
        struct pollfd p[2] = { { 0, POLLIN, 0 }, { D.pcm, POLLIN, 0 } };
        poll(p, D.pcm >= 0 ? 2 : 1, 50);
        int r;
        while ((r = next_event(&e)) > 0) {
            if (e.kind == EV_TIME && D.ntimes < TIMES_MAX) g_times[D.ntimes++] = (double)(e.mono_ns - D.origin) / 1e9 - e.ms / 1e3;
            if (e.kind == EV_STOP || e.kind == EV_IDLE) { stop = e.mono_ns; if (e.kind == EV_STOP) D.stop = stop; break; }
        }
        if (r < 0) { stop = mono_ns(); why = "the goggles' UI ended"; }
        if (D.write_err) { stop = mono_ns(); why = "storage error"; }
        if (!stop && mono_ns() >= space) {
            struct statvfs v;
            space = mono_ns() + 2000000000LL;
            if (fstatvfs(D.out, &v) == 0 && (uint64_t)v.f_bavail * v.f_frsize < TG_DVR_MIN_FREE_MB * 1000000ULL) { stop = mono_ns(); why = "storage full"; }
        }
    }
    if (D.pcm >= 0) pcm_take();
    pcm_drop();
    /* DJI ends its file shortly after the stop; the video is on the card then */
    for (int64_t end = mono_ns() + TG_DVR_NAME_WAIT_MS * 1000000LL; !*why && e.kind != EV_IDLE && mono_ns() < end;) {
        struct pollfd p = { 0, POLLIN, 0 };
        poll(&p, 1, 100);
        if (next_event(&e) < 0) break;
    }
    save(part, why);
    close(D.out);
    return 0;
}
