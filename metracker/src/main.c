/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * METracker — PlayOS port of the PSP tracker player UI.
 *
 * Graphics and input use raylib through the PlayOS backend; module playback and
 * tracker introspection use the WTFPL jar_xm/jar_mod cores vendored in raylib,
 * fed into a raylib AudioStream.
 */

#define _POSIX_C_SOURCE 200809L

#include <playos/playos.h>

#include "raylib.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define JAR_XM_IMPLEMENTATION
#include "jar_xm.h"
#define JAR_MOD_IMPLEMENTATION
#include "jar_mod.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define TAG "metracker"

#define SCRW 1920
#define SCRH 1080
#define FONT_BODY 40
#define FONT_TITLE 80
#define LINE_W 4

#define SAMPLE_RATE 44100
#define AUDIO_CHUNK_FRAMES 1024
#define TRACKER_CHANNELS 4
#define TRACKER_MAX_ROWS 256
#define TRACKER_VIEW_ROWS 8
#define TRACKER_SCOPE_FRAMES 1024
#define TRACKER_EQ_BANDS 16
#define TRACKER_WF_ROWS 8
#define MAX_MOD_BYTES (2u * 1024u * 1024u)
#define MAX_FPS_SAMPLES 120
#define MAX_TRACK_PATH 768

#define VIS_Y 664
#define VIS_H 280
#define VIS_PANEL_W 640
#define GRAPH_Y 716
#define GRAPH_H 224
#define GRAPH_CY (GRAPH_Y + GRAPH_H / 2)
#define VIS_CX(x) ((x) + VIS_PANEL_W / 2)
#define MEA_PI 3.14159265358979323846f

#define TAB_COUNT 4
#define FB_MAX 192
#define FB_NAME 128
#define FB_VISIBLE_ROWS 12

static const Color kBg = { 16, 16, 20, 255 };
static const Color kPanel = { 10, 12, 18, 255 };
static const Color kPanelHead = { 20, 24, 36, 255 };
static const Color kGrid = { 42, 42, 50, 255 };
static const Color kGridDim = { 28, 30, 40, 255 };
static const Color kText = { 200, 200, 208, 255 };
static const Color kRow = { 30, 42, 68, 255 };
static const Color kAccent = { 232, 176, 64, 255 };
static const Color kMeter = { 72, 192, 96, 255 };
static const Color kCyan = { 78, 196, 220, 255 };
static const Color kBlue = { 70, 140, 220, 255 };
static const Color kRed = { 238, 76, 68, 255 };
static const Color kGlowA = { 92, 68, 24, 255 };
static const Color kGlowM = { 22, 66, 32, 255 };
static const Color kPeak = { 250, 238, 200, 255 };
static const Color kDimText = { 116, 120, 136, 255 };
static const Color kHintText = { 92, 96, 108, 255 };

static const uint16_t kPeriod[36] = {
    856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
    428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
    214, 202, 190, 180, 169, 160, 151, 143, 135, 127, 120, 113
};
static const char *kNote[36] = {
    "C-1", "C#1", "D-1", "D#1", "E-1", "F-1", "F#1", "G-1", "G#1", "A-1", "A#1", "B-1",
    "C-2", "C#2", "D-2", "D#2", "E-2", "F-2", "F#2", "G-2", "G#2", "A-2", "A#2", "B-2",
    "C-3", "C#3", "D-3", "D#3", "E-3", "F-3", "F#3", "G-3", "G#3", "A-3", "A#3", "B-3"
};
static const char *const kTabNames[TAB_COUNT] = { "File", "Song", "Status", "Help" };
static const char *const kSemiNames[12] = {
    "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"
};

typedef struct {
    char note[4];
    char smp[4];
    char fx[5];
} tracker_cell;

typedef struct {
    uint8_t active;
    uint16_t volume;
} tracker_channel;

typedef struct {
    uint32_t patterns;
    uint32_t song_length;
    uint32_t channels;
    uint32_t rows;
    uint8_t orders[128];
} tracker_song;

typedef struct {
    uint32_t order;
    uint32_t row;
    uint32_t tick;
    uint32_t bpm;
    uint32_t speed;
    int playing;
} tracker_position;

typedef struct {
    uint32_t frames;
    int16_t left[TRACKER_SCOPE_FRAMES];
    int16_t right[TRACKER_SCOPE_FRAMES];
} tracker_scope;

typedef struct {
    int backend;
    uint32_t blocks;
    uint32_t underruns;
    uint32_t late;
    uint32_t max_us;
    uint32_t clips;
    uint32_t preclip_peak;
    uint32_t audio_cpu_permille;
    uint32_t me_load_permille;
} tracker_stats;

typedef struct {
    int kind;
    char path[MAX_TRACK_PATH];
    jar_xm_context_t *xm;
    jar_mod_context_t mod;
    int has_mod;
    int loaded;
    int playing;
    char title[33];
    uint32_t shown_pattern;
    int have_cells;
    uint32_t cell_rows;
    uint32_t cell_channels;
    tracker_cell cells[TRACKER_MAX_ROWS * TRACKER_CHANNELS];
} tracker_engine;

typedef struct {
    char name[FB_NAME];
    uint32_t size;
    uint8_t is_dir;
} FbEntry;

struct metracker {
    tracker_engine eng;
    uint8_t xm_buf[MAX_MOD_BYTES];

    AudioStream stream;
    int audio_ready;
    int stream_valid;
    int stream_paused;
    int suspended;
    float xm_float[AUDIO_CHUNK_FRAMES * 2];
    int16_t pcm[AUDIO_CHUNK_FRAMES * 2];

    tracker_song song;
    tracker_position pos;
    tracker_channel channels[TRACKER_CHANNELS];
    tracker_scope scope;
    tracker_stats stats;

    char title[33];
    int fatal;
    char error[192];

    float eq_left[TRACKER_EQ_BANDS];
    float eq_right[TRACKER_EQ_BANDS];
    float eq_peak_left[TRACKER_EQ_BANDS];
    float eq_peak_right[TRACKER_EQ_BANDS];
    float wf_hist[TRACKER_WF_ROWS][TRACKER_EQ_BANDS];
    float goertzel_coeff[TRACKER_EQ_BANDS];
    float scope_win[TRACKER_SCOPE_FRAMES];
    int16_t prev_left[TRACKER_SCOPE_FRAMES];
    int16_t prev_right[TRACKER_SCOPE_FRAMES];
    int prev_scope_valid;
    int scope_peak_l;
    int scope_peak_r;
    int visualizer_inited;
    float wl[TRACKER_SCOPE_FRAMES];
    float wr[TRACKER_SCOPE_FRAMES];
    int scope_mark_l;
    int scope_mark_r;

    int fps_samples[MAX_FPS_SAMPLES];
    int fps_count;
    uint32_t cpu_permille;
    uint64_t cpu_run_last;
    uint64_t cpu_wall_last;
    double last_perf_log;

    int active_tab;
    int panel_open;
    int fb_root;
    char fb_rel[256];
    char fb_display[300];
    char fb_status[192];
    int fb_count;
    int fb_sel;
    int fb_scroll;
    FbEntry fb_entries[FB_MAX];
    char install_root[512];
    char saves_root[512];

    double logic_acc;
    volatile sig_atomic_t terminate_requested;
};

static struct metracker g;

static void
handle_terminate_signal(int sig)
{
    (void)sig;
    g.terminate_requested = 1;
}

static const char *
lifecycle_name(PlayOSLifecycleEvent ev)
{
    switch (ev) {
    case PLAYOS_LIFECYCLE_FOREGROUND: return "foreground";
    case PLAYOS_LIFECYCLE_BACKGROUND: return "background";
    case PLAYOS_LIFECYCLE_SUSPEND:    return "suspend";
    case PLAYOS_LIFECYCLE_RESUME:     return "resume";
    case PLAYOS_LIFECYCLE_TERMINATE:  return "terminate";
    }
    return "unknown";
}

/* ── Small helpers ──────────────────────────────────────────────────────── */

static void
path_join(char *dst, size_t cap, const char *dir, const char *name)
{
    const size_t n = strlen(dir);

    if (n > 0u && dir[n - 1u] == '/')
        snprintf(dst, cap, "%s%s", dir, name);
    else
        snprintf(dst, cap, "%s/%s", dir, name);
}

static void
mkdir_p(const char *path)
{
    char tmp[512];
    size_t len = strlen(path);

    if (len == 0u || len >= sizeof(tmp))
        return;
    memcpy(tmp, path, len + 1u);
    while (len > 1u && tmp[len - 1u] == '/')
        tmp[--len] = '\0';
    for (size_t i = 1u; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            (void)mkdir(tmp, 0755);
            tmp[i] = '/';
        }
    }
    (void)mkdir(tmp, 0755);
}

static int
ends_with_ci(const char *name, const char *ext)
{
    const size_t n = strlen(name);
    const size_t e = strlen(ext);

    if (n < e)
        return 0;
    name += n - e;
    while (*ext != '\0') {
        char a = *name;
        char b = *ext;

        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b)
            return 0;
        name++;
        ext++;
    }
    return 1;
}

static void
sanitize_title(const char *src, size_t src_len, char *dst, size_t cap)
{
    size_t n = 0;

    if (cap == 0u)
        return;
    for (size_t i = 0; i < src_len && i < 32u && n + 1u < cap; i++) {
        const unsigned char c = (unsigned char)src[i];

        if (c == 0u)
            break;
        dst[n++] = (c >= 32u && c < 127u) ? (char)c : '.';
    }
    while (n > 0u && dst[n - 1u] == ' ')
        n--;
    dst[n] = '\0';
    if (n == 0u)
        snprintf(dst, cap, "METracker");
}

static void
xm_note_name(uint8_t note, char out[4])
{
    if (note == 0u) {
        memcpy(out, "---", 4);
        return;
    }
    if (note >= 97u) {
        memcpy(out, "OFF", 4);
        return;
    }
    {
        const uint8_t idx = (uint8_t)(note - 1u);
        const unsigned octave = idx / 12u;
        const unsigned semi = idx % 12u;

        snprintf(out, 4, "%s%u", kSemiNames[semi], octave);
    }
}

static void
mod_note_name(uint32_t period, char out[4])
{
    uint32_t best = 0;
    uint32_t best_d = 0xFFFFFFFFu;

    if (period == 0u) {
        memcpy(out, "---", 4);
        return;
    }
    for (uint32_t i = 0; i < 36u; i++) {
        const uint32_t d = (period > kPeriod[i]) ? period - kPeriod[i]
                                                  : kPeriod[i] - period;

        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    snprintf(out, 4, "%s", kNote[best]);
}

static void
format_sample(uint8_t sample, char out[4])
{
    if (sample == 0u)
        snprintf(out, 4, "..");
    else if (sample < 100u)
        snprintf(out, 4, "%02u", (unsigned)sample);
    else
        snprintf(out, 4, "%03u", (unsigned)sample);
}

static void
format_effect(uint8_t effect, uint8_t param, char out[5])
{
    if (effect == 0u && param == 0u)
        snprintf(out, 5, "....");
    else
        snprintf(out, 5, "%02X%02X", (unsigned)effect, (unsigned)param);
}

static void
cell_init(tracker_cell *c)
{
    memcpy(c->note, "---", 4);
    memcpy(c->smp, "..", 3);
    memcpy(c->fx, "....", 5);
}

/* ── Tracker engine ─────────────────────────────────────────────────────── */

static int
read_module_file(const char *path, uint8_t *buf, size_t cap, size_t *out_len)
{
    struct stat st;
    int fd;
    size_t total = 0;

    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return -1;
    if (st.st_size <= 0 || (size_t)st.st_size > cap)
        return -1;
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    while (total < (size_t)st.st_size) {
        const ssize_t n = read(fd, buf + total, (size_t)st.st_size - total);

        if (n <= 0)
            break;
        total += (size_t)n;
    }
    close(fd);
    if (total != (size_t)st.st_size)
        return -1;
    *out_len = total;
    return 0;
}

static void
engine_unload(void)
{
    if (g.eng.kind == 1 && g.eng.xm != NULL) {
        jar_xm_free_context(g.eng.xm);
        g.eng.xm = NULL;
    } else if (g.eng.kind == 2 && g.eng.has_mod) {
        jar_mod_unload(&g.eng.mod);
        g.eng.has_mod = 0;
    }
    if (g.stream_valid) {
        StopAudioStream(g.stream);
        g.stream_paused = 0;
    }
    g.eng.kind = 0;
    g.eng.loaded = 0;
    g.eng.playing = 0;
    g.eng.shown_pattern = 0xFFFFFFFFu;
    g.eng.have_cells = 0;
    g.eng.cell_rows = 0;
    g.eng.cell_channels = 0;
    g.eng.title[0] = '\0';
    g.title[0] = '\0';
    g.eng.path[0] = '\0';
    g.pos.playing = 0;
    g.scope.frames = 0;
    memset(g.channels, 0, sizeof(g.channels));
}

static int
engine_load_xm(const char *path, char *err, size_t errsz)
{
    size_t bytes = 0;
    jar_xm_context_t *ctx = NULL;
    int rc;

    if (read_module_file(path, g.xm_buf, sizeof(g.xm_buf), &bytes) != 0) {
        snprintf(err, errsz, "cannot read XM module: %.120s", path);
        return -1;
    }
    rc = jar_xm_create_context_safe(&ctx, (const char *)g.xm_buf, bytes,
                                    SAMPLE_RATE);
    if (rc != 0 || ctx == NULL) {
        snprintf(err, errsz, "invalid XM module (error %d): %.100s", rc, path);
        return -1;
    }
    jar_xm_set_max_loop_count(ctx, 0);
    g.eng.xm = ctx;
    g.eng.kind = 1;
    g.eng.loaded = 1;
    sanitize_title(jar_xm_get_module_name(ctx),
                   jar_xm_get_module_name(ctx) ? 32u : 0u,
                   g.eng.title, sizeof(g.eng.title));
    g.song.patterns = ctx->module.num_patterns;
    g.song.song_length = ctx->module.length;
    g.song.channels = ctx->module.num_channels;
    g.song.rows = 64u;
    {
        uint32_t max_rows = 0;

        for (uint32_t i = 0; i < ctx->module.num_patterns; i++) {
            if (ctx->module.patterns[i].num_rows > max_rows)
                max_rows = ctx->module.patterns[i].num_rows;
        }
        if (max_rows > 0u)
            g.song.rows = max_rows;
        memset(g.song.orders, 0, sizeof(g.song.orders));
        for (uint32_t i = 0; i < 128u && i < ctx->module.length; i++)
            g.song.orders[i] = ctx->module.pattern_table[i];
    }
    return 0;
}

static int
engine_load_mod(const char *path, char *err, size_t errsz)
{
    jar_mod_context_t *m = &g.eng.mod;
    mulong sz;

    jar_mod_init(m);
    jar_mod_setcfg(m, SAMPLE_RATE, 16, 1, 1, 1);
    sz = jar_mod_load_file(m, path);
    if (sz == 0) {
        snprintf(err, errsz, "invalid MOD module: %.120s", path);
        return -1;
    }
    g.eng.kind = 2;
    g.eng.has_mod = 1;
    g.eng.loaded = 1;
    sanitize_title((const char *)m->song.title, sizeof(m->song.title),
                   g.eng.title, sizeof(g.eng.title));
    g.song.channels = m->number_of_channels;
    g.song.song_length = m->song.length;
    g.song.rows = 64u;
    {
        uint32_t max_p = 0;

        for (uint32_t i = 0; i < m->song.length && i < 128u; i++) {
            if (m->song.patterntable[i] > max_p)
                max_p = m->song.patterntable[i];
        }
        g.song.patterns = max_p + 1u;
        memset(g.song.orders, 0, sizeof(g.song.orders));
        for (uint32_t i = 0; i < 128u && i < m->song.length; i++)
            g.song.orders[i] = m->song.patterntable[i];
    }
    return 0;
}

static int
engine_load(const char *path, char *err, size_t errsz)
{
    engine_unload();
    if (err != NULL && errsz > 0u)
        err[0] = '\0';
    if (ends_with_ci(path, ".xm")) {
        if (engine_load_xm(path, err, errsz) != 0)
            return -1;
    } else if (ends_with_ci(path, ".mod")) {
        if (engine_load_mod(path, err, errsz) != 0)
            return -1;
    } else {
        snprintf(err, errsz, "unsupported module type: %.120s", path);
        return -1;
    }
    snprintf(g.eng.path, sizeof(g.eng.path), "%s", path);
    snprintf(g.title, sizeof(g.title), "%s", g.eng.title);
    g.eng.shown_pattern = 0xFFFFFFFFu;
    g.eng.have_cells = 0;
    g.pos.order = 0;
    g.pos.row = 0;
    g.pos.tick = 0;
    g.pos.playing = 0;
    g.scope.frames = 0;
    g.stats.clips = 0;
    g.stats.max_us = 0;
    PLAYOS_LOG_I(TAG, "loaded %s (%s, %u patterns, %u channels)",
                 path, g.eng.kind == 1 ? "XM" : "MOD",
                 (unsigned)g.song.patterns, (unsigned)g.song.channels);
    return 0;
}

static void
engine_generate_chunk(int16_t *out, int frames)
{
    uint32_t clips = 0;
    uint64_t t0;

    if (!g.eng.loaded || !g.eng.playing || g.eng.kind == 0) {
        memset(out, 0, (size_t)frames * 2u * sizeof(int16_t));
        return;
    }
    t0 = (uint64_t)(GetTime() * 1e6);
    if (g.eng.kind == 1) {
        jar_xm_generate_samples(g.eng.xm, g.xm_float, (size_t)frames);
        for (int i = 0; i < frames * 2; i++) {
            float v = g.xm_float[i];

            if (v > 1.0f) {
                v = 1.0f;
                clips++;
            } else if (v < -1.0f) {
                v = -1.0f;
                clips++;
            }
            out[i] = (int16_t)(v * 32767.0f);
        }
        g.stats.clips += clips;
    } else if (g.eng.kind == 2) {
        jar_mod_fillbuffer(&g.eng.mod, out, (unsigned long)frames, NULL);
    }
    {
        const uint64_t t1 = (uint64_t)(GetTime() * 1e6);
        const uint32_t us = (t1 > t0) ? (uint32_t)(t1 - t0) : 0u;

        if (us > g.stats.max_us)
            g.stats.max_us = us;
        if (us > 0u) {
            const uint32_t chunk_us =
                (uint32_t)((double)frames * 1000000.0 / (double)SAMPLE_RATE);

            g.stats.audio_cpu_permille =
                (chunk_us > 0u) ? (uint32_t)((uint64_t)us * 1000u / chunk_us)
                                : 1000u;
            if (g.stats.audio_cpu_permille > 1000u)
                g.stats.audio_cpu_permille = 1000u;
        }
    }
    if (g.scope.frames >= TRACKER_SCOPE_FRAMES) {
        for (uint32_t i = 0; i < TRACKER_SCOPE_FRAMES; i++) {
            g.scope.left[i] = out[i * 2];
            g.scope.right[i] = out[i * 2 + 1];
        }
    } else {
        g.scope.frames = (uint32_t)frames;
        for (uint32_t i = 0; i < (uint32_t)frames && i < TRACKER_SCOPE_FRAMES; i++) {
            g.scope.left[i] = out[i * 2];
            g.scope.right[i] = out[i * 2 + 1];
        }
    }
}

static void
audio_push_chunk(void)
{
    engine_generate_chunk(g.pcm, AUDIO_CHUNK_FRAMES);
    g.stats.blocks++;
    if (g.stream_valid) {
        UpdateAudioStream(g.stream, g.pcm, AUDIO_CHUNK_FRAMES);
        if (!IsAudioStreamPlaying(g.stream))
            PlayAudioStream(g.stream);
        g.stream_paused = 0;
    }
}

static int
engine_start(void)
{
    if (!g.eng.loaded)
        return -1;
    if (g.eng.kind == 1 && g.eng.xm != NULL) {
        jar_xm_reset(g.eng.xm);
        jar_xm_set_max_loop_count(g.eng.xm, 0);
    } else if (g.eng.kind == 2 && g.eng.has_mod) {
        jar_mod_seek_start(&g.eng.mod);
    }
    g.eng.playing = 1;
    g.eng.shown_pattern = 0xFFFFFFFFu;
    g.eng.have_cells = 0;
    g.scope.frames = 0;
    if (g.stream_valid) {
        StopAudioStream(g.stream);
        g.stream_paused = 0;
        audio_push_chunk();
        audio_push_chunk();
        PlayAudioStream(g.stream);
    }
    PLAYOS_LOG_I(TAG, "start %.120s", g.eng.path);
    return 0;
}

static void
engine_stop(void)
{
    if (!g.eng.loaded)
        return;
    g.eng.playing = 0;
    g.pos.playing = 0;
    g.scope.frames = 0;
    if (g.stream_valid) {
        StopAudioStream(g.stream);
        g.stream_paused = 0;
    }
    PLAYOS_LOG_I(TAG, "stop %.120s", g.eng.path);
}

static void
engine_fill_cells_xm(void)
{
    jar_xm_context_t *ctx = g.eng.xm;
    uint32_t pattern;
    jar_xm_pattern_t *pat;
    uint32_t rows;
    uint32_t chans;

    if (ctx == NULL || ctx->current_table_index >= ctx->module.length) {
        g.eng.cell_rows = 0;
        g.eng.cell_channels = 0;
        g.eng.have_cells = 0;
        return;
    }
    pattern = ctx->module.pattern_table[ctx->current_table_index];
    if (pattern >= ctx->module.num_patterns) {
        g.eng.cell_rows = 0;
        g.eng.cell_channels = 0;
        g.eng.have_cells = 0;
        return;
    }
    pat = &ctx->module.patterns[pattern];
    rows = pat->num_rows > TRACKER_MAX_ROWS ? TRACKER_MAX_ROWS : pat->num_rows;
    chans = ctx->module.num_channels > TRACKER_CHANNELS
                ? TRACKER_CHANNELS : ctx->module.num_channels;
    for (uint32_t i = 0; i < TRACKER_MAX_ROWS * TRACKER_CHANNELS; i++)
        cell_init(&g.eng.cells[i]);
    for (uint32_t r = 0; r < rows; r++) {
        for (uint32_t ch = 0; ch < chans; ch++) {
            const jar_xm_pattern_slot_t *slot =
                &pat->slots[r * ctx->module.num_channels + ch];
            tracker_cell *cell = &g.eng.cells[r * TRACKER_CHANNELS + ch];

            xm_note_name(slot->note, cell->note);
            format_sample(slot->instrument, cell->smp);
            format_effect(slot->effect_type, slot->effect_param, cell->fx);
        }
    }
    g.eng.cell_rows = rows;
    g.eng.cell_channels = chans;
    g.eng.have_cells = 1;
}

static void
engine_fill_cells_mod(void)
{
    jar_mod_context_t *m = &g.eng.mod;
    uint32_t pattern;
    const note *base;
    uint32_t chans;

    if (m->tablepos >= m->song.length) {
        g.eng.cell_rows = 0;
        g.eng.cell_channels = 0;
        g.eng.have_cells = 0;
        return;
    }
    pattern = m->song.patterntable[m->tablepos];
    if (pattern >= 128u || m->patterndata[pattern] == NULL ||
        m->number_of_channels == 0u) {
        g.eng.cell_rows = 0;
        g.eng.cell_channels = 0;
        g.eng.have_cells = 0;
        return;
    }
    base = m->patterndata[pattern];
    chans = m->number_of_channels > TRACKER_CHANNELS
                ? TRACKER_CHANNELS : m->number_of_channels;
    for (uint32_t i = 0; i < TRACKER_MAX_ROWS * TRACKER_CHANNELS; i++)
        cell_init(&g.eng.cells[i]);
    for (uint32_t r = 0; r < 64u; r++) {
        for (uint32_t ch = 0; ch < chans; ch++) {
            const note *n = base + r * m->number_of_channels + ch;
            tracker_cell *cell = &g.eng.cells[r * TRACKER_CHANNELS + ch];
            const uint32_t period = ((uint32_t)(n->sampperiod & 0x0Fu) << 8) |
                                    (uint32_t)n->period;
            const uint8_t sample = (uint8_t)((n->sampperiod & 0xF0u) |
                                             (n->sampeffect >> 4));
            const uint8_t cmd = (uint8_t)(n->sampeffect & 0x0Fu);
            const uint8_t param = (uint8_t)n->effect;

            mod_note_name(period, cell->note);
            format_sample(sample, cell->smp);
            format_effect(cmd, param, cell->fx);
        }
    }
    g.eng.cell_rows = 64u;
    g.eng.cell_channels = chans;
    g.eng.have_cells = 1;
}

static void
engine_sync_state(void)
{
    if (!g.eng.loaded) {
        g.pos.playing = 0;
        return;
    }
    if (g.eng.kind == 1 && g.eng.xm != NULL) {
        jar_xm_context_t *ctx = g.eng.xm;
        uint32_t pattern;
        uint8_t order = 0;
        uint8_t row = 0;
        uint16_t bpm = 0;
        uint16_t tempo = 0;

        jar_xm_get_position(ctx, &order, NULL, &row, NULL);
        jar_xm_get_playing_speed(ctx, &bpm, &tempo);
        g.pos.order = order < 128u ? order : 0u;
        g.pos.row = row;
        g.pos.tick = ctx->current_tick;
        g.pos.bpm = bpm;
        g.pos.speed = tempo;
        g.pos.playing = g.eng.playing;
        if (order < ctx->module.length) {
            pattern = ctx->module.pattern_table[order];
            if (pattern != g.eng.shown_pattern ||
                (g.eng.have_cells && g.eng.cell_rows == 0u)) {
                g.eng.shown_pattern = pattern;
                engine_fill_cells_xm();
            }
        }
        for (uint32_t ch = 0; ch < TRACKER_CHANNELS; ch++) {
            if (ch < ctx->module.num_channels) {
                const jar_xm_channel_context_t *c = &ctx->channels[ch];
                float vol = c->actual_volume;

                if (vol < 0.0f) vol = 0.0f;
                if (vol > 1.0f) vol = 1.0f;
                g.channels[ch].volume = (uint16_t)(vol * 64.0f + 0.5f);
                g.channels[ch].active =
                    (c->sample != NULL && vol > 0.001f) ? 1u : 0u;
            } else {
                g.channels[ch].volume = 0;
                g.channels[ch].active = 0;
            }
        }
    } else if (g.eng.kind == 2 && g.eng.has_mod) {
        jar_mod_context_t *m = &g.eng.mod;
        const uint32_t nch = m->number_of_channels ? m->number_of_channels : 4u;
        const uint32_t pattern = (m->tablepos < m->song.length)
                                     ? m->song.patterntable[m->tablepos] : 0u;

        g.pos.order = m->tablepos;
        g.pos.row = m->patternpos / nch;
        g.pos.tick = 0;
        g.pos.bpm = m->bpm;
        g.pos.speed = m->song.speed;
        g.pos.playing = g.eng.playing;
        if (pattern != g.eng.shown_pattern) {
            g.eng.shown_pattern = pattern;
            engine_fill_cells_mod();
        }
        for (uint32_t ch = 0; ch < TRACKER_CHANNELS; ch++) {
            if (ch < m->number_of_channels) {
                uint16_t vol = m->channels[ch].volume;

                if (vol > 64u)
                    vol = 64u;
                g.channels[ch].volume = vol;
                g.channels[ch].active =
                    (m->channels[ch].period != 0u && vol > 0u) ? 1u : 0u;
            } else {
                g.channels[ch].volume = 0;
                g.channels[ch].active = 0;
            }
        }
    }
}

static void
audio_pump(void)
{
    if (!g.stream_valid || !g.eng.loaded || !g.eng.playing || g.suspended)
        return;
    for (int n = 0; n < 2; n++) {
        if (!IsAudioStreamProcessed(g.stream))
            break;
        audio_push_chunk();
    }
}

/* ── Visualizer ─────────────────────────────────────────────────────────── */

static void
init_visualizer(void)
{
    if (g.visualizer_inited)
        return;
    for (uint32_t i = 0; i < TRACKER_SCOPE_FRAMES; i++) {
        g.scope_win[i] = 0.5f - 0.5f * cosf(2.0f * MEA_PI * (float)i /
                                            (float)(TRACKER_SCOPE_FRAMES - 1u));
    }
    for (int i = 0; i < TRACKER_EQ_BANDS; i++) {
        const float f = 160.0f * powf(11000.0f / 160.0f,
                                      (float)i / (float)(TRACKER_EQ_BANDS - 1));
        const float w = 2.0f * MEA_PI * f / (float)SAMPLE_RATE;

        g.goertzel_coeff[i] = 2.0f * cosf(w);
    }
    g.visualizer_inited = 1;
}

static void
visualizer_update(void)
{
    const uint32_t frames = g.scope.frames > TRACKER_SCOPE_FRAMES
                                ? TRACKER_SCOPE_FRAMES : g.scope.frames;
    const float norm = (frames >= 2u) ? 4.0f / ((float)frames * 32768.0f) : 0.0f;
    const float norm2 = norm * norm;

    init_visualizer();
    if (frames >= 2u) {
        for (uint32_t i = 0; i < frames; i++) {
            const float w = g.scope_win[i];

            g.wl[i] = (float)g.scope.left[i] * w;
            g.wr[i] = (float)g.scope.right[i] * w;
        }
    } else {
        for (uint32_t i = 0; i < TRACKER_SCOPE_FRAMES; i++) {
            g.wl[i] = 0.0f;
            g.wr[i] = 0.0f;
        }
    }
    for (int b = 0; b < TRACKER_EQ_BANDS; b++) {
        float sl1 = 0.0f, sl2 = 0.0f, sr1 = 0.0f, sr2 = 0.0f;
        float pl, pr, vl, vr, el, er;
        const float coeff = g.goertzel_coeff[b];

        if (frames >= 2u) {
            for (uint32_t i = 0; i < frames; i++) {
                const float l = g.wl[i] + coeff * sl1 - sl2;
                const float r = g.wr[i] + coeff * sr1 - sr2;

                sl2 = sl1;
                sl1 = l;
                sr2 = sr1;
                sr1 = r;
            }
        }
        pl = sl1 * sl1 + sl2 * sl2 - coeff * sl1 * sl2;
        pr = sr1 * sr1 + sr2 * sr2 - coeff * sr1 * sr2;
        if (pl < 0.0f) pl = 0.0f;
        if (pr < 0.0f) pr = 0.0f;
        vl = (frames >= 2u) ? sqrtf(sqrtf(pl * norm2)) * 2.4f : 0.0f;
        vr = (frames >= 2u) ? sqrtf(sqrtf(pr * norm2)) * 2.4f : 0.0f;
        if (vl > 1.0f) vl = 1.0f;
        if (vr > 1.0f) vr = 1.0f;
        el = g.eq_left[b];
        er = g.eq_right[b];
        if (vl > el) el += (vl - el) * 0.70f; else el *= 0.84f;
        if (vr > er) er += (vr - er) * 0.70f; else er *= 0.84f;
        if (el < 0.004f) el = 0.0f;
        if (er < 0.004f) er = 0.0f;
        g.eq_left[b] = el;
        g.eq_right[b] = er;
        g.eq_peak_left[b] = (el > g.eq_peak_left[b])
                                ? el : g.eq_peak_left[b] * 0.965f;
        g.eq_peak_right[b] = (er > g.eq_peak_right[b])
                                 ? er : g.eq_peak_right[b] * 0.965f;
        if (g.eq_peak_left[b] < 0.01f) g.eq_peak_left[b] = 0.0f;
        if (g.eq_peak_right[b] < 0.01f) g.eq_peak_right[b] = 0.0f;
    }
    for (int r = TRACKER_WF_ROWS - 1; r > 0; r--)
        memcpy(g.wf_hist[r], g.wf_hist[r - 1], sizeof(g.wf_hist[0]));
    for (int b = 0; b < TRACKER_EQ_BANDS; b++) {
        g.wf_hist[0][b] = (g.eq_left[b] > g.eq_right[b])
                              ? g.eq_left[b] : g.eq_right[b];
    }
}

/* ── Drawing ────────────────────────────────────────────────────────────── */

static Color
dim_color(Color c, float f)
{
    Color o;

    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    o.r = (unsigned char)((float)c.r * f);
    o.g = (unsigned char)((float)c.g * f);
    o.b = (unsigned char)((float)c.b * f);
    o.a = 255;
    return o;
}

static Color
spectrum_color(float v)
{
    if (v > 0.78f) return kRed;
    if (v > 0.50f) return kAccent;
    if (v > 0.24f) return kMeter;
    return kBlue;
}

static Color
eq_color(float v, int right)
{
    if (v > 0.78f) return kRed;
    if (right) {
        if (v > 0.46f) return kMeter;
        return (Color){ 42, 130, 170, 255 };
    }
    if (v > 0.46f) return kAccent;
    return (Color){ 132, 86, 32, 255 };
}

static void
draw_meter(int x, int y, const char *label, uint32_t permille, int available,
           Color fill)
{
    char pct[8];
    const int bx = x + 136;
    const int bw = 360;

    DrawText(label, x, y, FONT_BODY, kText);
    DrawRectangle(bx, y, bw, 32, kGrid);
    if (available) {
        uint32_t p = permille;
        const int w = (int)((uint64_t)p * (uint32_t)bw / 1000u);

        if (p > 1000u) p = 1000u;
        if (w > 0) DrawRectangle(bx, y, w, 32, fill);
        if (p >= 1000u) {
            strcpy(pct, "100%");
        } else if (p >= 100u) {
            pct[0] = (char)('0' + p / 100u);
            pct[1] = (char)('0' + (p / 10u) % 10u);
            pct[2] = '.';
            pct[3] = (char)('0' + p % 10u);
            pct[4] = '%';
            pct[5] = '\0';
        } else {
            pct[0] = (char)('0' + p / 10u);
            pct[1] = '.';
            pct[2] = (char)('0' + p % 10u);
            pct[3] = '%';
            pct[4] = '\0';
        }
    } else {
        strcpy(pct, "n/a");
    }
    DrawText(pct, bx + bw + 16, y, FONT_BODY, kText);
}

static void
draw_panel_bg(int x)
{
    DrawRectangle(x, VIS_Y, VIS_PANEL_W, VIS_H, kPanel);
    DrawRectangle(x + 4, VIS_Y + 4, VIS_PANEL_W - 8, 48, kPanelHead);
    DrawRectangle(x, VIS_Y, VIS_PANEL_W, LINE_W, kGrid);
    DrawRectangle(x, VIS_Y + VIS_H - LINE_W, VIS_PANEL_W, LINE_W, kGrid);
    DrawRectangle(x, VIS_Y, LINE_W, VIS_H, kGrid);
    DrawRectangle(x + VIS_PANEL_W - LINE_W, VIS_Y, LINE_W, VIS_H, kGrid);
}

static void
draw_visualizer_chrome(void)
{
    draw_panel_bg(0);
    draw_panel_bg(VIS_PANEL_W);
    draw_panel_bg(2 * VIS_PANEL_W);

    DrawRectangle(520, VIS_Y + 20, 16, 16, kAccent);
    DrawRectangle(584, VIS_Y + 20, 16, 16, kMeter);
    DrawRectangle(VIS_PANEL_W + 520, VIS_Y + 20, 16, 16, kAccent);
    DrawRectangle(VIS_PANEL_W + 584, VIS_Y + 20, 16, 16, kMeter);

    DrawText("SCOPE", 16, VIS_Y + 8, FONT_BODY, kAccent);
    DrawText("L", 540, VIS_Y + 8, FONT_BODY, kText);
    DrawText("R", 604, VIS_Y + 8, FONT_BODY, kText);
    DrawText("SPECTRUM", VIS_PANEL_W + 16, VIS_Y + 8, FONT_BODY, kCyan);
    DrawText("L", VIS_PANEL_W + 540, VIS_Y + 8, FONT_BODY, kText);
    DrawText("R", VIS_PANEL_W + 604, VIS_Y + 8, FONT_BODY, kText);
    DrawText("3D WATERFALL", 2 * VIS_PANEL_W + 16, VIS_Y + 8, FONT_BODY, kCyan);
}

static void
draw_polyline_thick(const Vector2 *pts, int n, float thick, Color c)
{
    for (int i = 1; i < n; i++)
        DrawLineEx(pts[i - 1], pts[i], thick, c);
}

static void
draw_visualizer_lines(void)
{
    Vector2 pts[128];
    const int px = 0;
    const int gx = 32;
    const int gw = 576;
    const int gy = GRAPH_Y;
    const int gh = GRAPH_H;
    const int cy = GRAPH_CY;
    const uint32_t frames = g.scope.frames > TRACKER_SCOPE_FRAMES
                                ? TRACKER_SCOPE_FRAMES : g.scope.frames;

    (void)px;
    for (int r = 1; r < 4; r++)
        DrawLineEx((Vector2){ (float)gx, (float)(gy + r * gh / 4) },
                   (Vector2){ (float)(gx + gw - 1), (float)(gy + r * gh / 4) },
                   LINE_W, kGridDim);
    for (int c = 1; c < 4; c++)
        DrawLineEx((Vector2){ (float)(gx + c * gw / 4), (float)gy },
                   (Vector2){ (float)(gx + c * gw / 4), (float)(gy + gh - 1) },
                   LINE_W, kGridDim);
    DrawLineEx((Vector2){ (float)gx, (float)cy },
               (Vector2){ (float)(gx + gw - 1), (float)cy }, LINE_W, kGrid);

    g.scope_mark_l = -1;
    g.scope_mark_r = -1;
    if (frames >= 2u) {
        int peak_l = 0;
        int peak_r = 0;

        if (g.prev_scope_valid) {
            for (int ch = 0; ch < 2; ch++) {
                const int16_t *src = ch ? g.prev_right : g.prev_left;
                const Color glow = ch ? kGlowM : kGlowA;
                const int npts = 64;

                for (int i = 0; i < npts; i++) {
                    const uint32_t idx =
                        (uint32_t)i * (frames - 1u) / (uint32_t)(npts - 1);
                    const int x = gx + i * (gw - 1) / (npts - 1);
                    int y = cy - (int)((int32_t)src[idx] * 96 / 32768);

                    if (y < gy) y = gy;
                    if (y > gy + gh - 1) y = gy + gh - 1;
                    pts[i] = (Vector2){ (float)x, (float)y };
                }
                draw_polyline_thick(pts, npts, LINE_W, glow);
            }
        }
        {
            const int npts = frames < 128u ? (int)frames : 128;
            uint32_t start = 0;

            for (uint32_t i = 1; i < frames; i++) {
                if (g.scope.left[i - 1u] <= 0 && g.scope.left[i] > 0) {
                    start = i;
                    break;
                }
            }
            for (int ch = 0; ch < 2; ch++) {
                const int16_t *src = ch ? g.scope.right : g.scope.left;
                const Color core = ch ? kMeter : kAccent;

                for (int i = 0; i < npts; i++) {
                    const uint32_t idx =
                        (start + (uint32_t)i * frames / (uint32_t)npts) % frames;
                    const int x = gx + i * (gw - 1) / (npts - 1);
                    const int16_t sample = src[idx];
                    const int abs_sample = sample < 0 ? -(int)sample : (int)sample;
                    int y;

                    if (ch == 0) {
                        if (abs_sample > peak_l) peak_l = abs_sample;
                    } else {
                        if (abs_sample > peak_r) peak_r = abs_sample;
                    }
                    y = cy - (int)((int32_t)sample * 96 / 32768);
                    if (y < gy) y = gy;
                    if (y > gy + gh - 1) y = gy + gh - 1;
                    pts[i] = (Vector2){ (float)x, (float)y };
                }
                draw_polyline_thick(pts, npts, LINE_W, core);
            }
        }
        if (peak_l > g.scope_peak_l) g.scope_peak_l = peak_l;
        else g.scope_peak_l = (int)((float)g.scope_peak_l * 0.985f);
        if (peak_r > g.scope_peak_r) g.scope_peak_r = peak_r;
        else g.scope_peak_r = (int)((float)g.scope_peak_r * 0.985f);
        if (g.scope_peak_l > 0) {
            int y = cy - (int)((int32_t)g.scope_peak_l * 96 / 32768);

            if (y < gy) y = gy;
            g.scope_mark_l = y;
        }
        if (g.scope_peak_r > 0) {
            int y = cy - (int)((int32_t)g.scope_peak_r * 96 / 32768);

            if (y < gy) y = gy;
            g.scope_mark_r = y;
        }
        memset(g.prev_left, 0, sizeof(g.prev_left));
        memset(g.prev_right, 0, sizeof(g.prev_right));
        memcpy(g.prev_left, g.scope.left, frames * sizeof(int16_t));
        memcpy(g.prev_right, g.scope.right, frames * sizeof(int16_t));
        g.prev_scope_valid = 1;
    }
    for (int r = 1; r < 4; r++) {
        const int y = GRAPH_Y + r * GRAPH_H / 4;

        DrawLineEx((Vector2){ (float)(VIS_PANEL_W + 24), (float)y },
                   (Vector2){ (float)(VIS_PANEL_W + VIS_PANEL_W - 28), (float)y },
                   LINE_W, kGridDim);
    }
    DrawLineEx((Vector2){ (float)(VIS_PANEL_W + 24), (float)GRAPH_CY },
               (Vector2){ (float)(VIS_PANEL_W + VIS_PANEL_W - 28),
                          (float)GRAPH_CY }, LINE_W, kGrid);
    {
        const int px_wf = 2 * VIS_PANEL_W;
        const float cx = (float)VIS_CX(px_wf);

        for (int r = TRACKER_WF_ROWS - 1; r >= 0; r--) {
            const float scale = 1.0f - (float)r * 0.062f;
            const int baseY = (int)(932.0f - (float)r * 18.4f + 0.5f);
            const float halfW = 264.0f * scale;

            DrawLineEx((Vector2){ cx - halfW, (float)baseY },
                       (Vector2){ cx + halfW, (float)baseY }, LINE_W, kGridDim);
        }
        for (int r = 0; r < TRACKER_WF_ROWS - 1; r++) {
            const float s0 = 1.0f - (float)r * 0.062f;
            const float s1 = 1.0f - (float)(r + 1) * 0.062f;
            const int y0 = (int)(932.0f - (float)r * 18.4f + 0.5f);
            const int y1 = (int)(932.0f - (float)(r + 1) * 18.4f + 0.5f);

            DrawLineEx((Vector2){ cx - 264.0f * s0, (float)y0 },
                       (Vector2){ cx - 264.0f * s1, (float)y1 },
                       LINE_W, kGridDim);
            DrawLineEx((Vector2){ cx + 264.0f * s0, (float)y0 },
                       (Vector2){ cx + 264.0f * s1, (float)y1 },
                       LINE_W, kGridDim);
        }
    }
}

static void
draw_visualizer_bars(void)
{
    if (g.scope_mark_l >= 0)
        DrawRectangle(592, g.scope_mark_l, 16, LINE_W, kAccent);
    if (g.scope_mark_r >= 0)
        DrawRectangle(592, g.scope_mark_r, 16, LINE_W, kMeter);
    {
        const int px = VIS_PANEL_W;
        const int x0 = px + 32;
        const int step = 36;
        const int bw = 32;

        for (int b = 0; b < TRACKER_EQ_BANDS; b++) {
            const int bx = x0 + b * step;
            int hl = (int)(g.eq_left[b] * 108.0f + 0.5f);
            int hr = (int)(g.eq_right[b] * 108.0f + 0.5f);
            int pl = (int)(g.eq_peak_left[b] * 108.0f + 0.5f);
            int pr = (int)(g.eq_peak_right[b] * 108.0f + 0.5f);

            if (hl > 108) hl = 108;
            if (hr > 108) hr = 108;
            if (pl > 108) pl = 108;
            if (pr > 108) pr = 108;
            if (hl > 0)
                DrawRectangle(bx, GRAPH_CY - hl, bw, hl,
                              eq_color(g.eq_left[b], 0));
            if (hr > 0)
                DrawRectangle(bx, GRAPH_CY + LINE_W, bw, hr,
                              eq_color(g.eq_right[b], 1));
            if (pl > 0) {
                int y = GRAPH_CY - pl;

                if (y < GRAPH_Y) y = GRAPH_Y;
                DrawRectangle(bx, y, bw, LINE_W, kPeak);
            }
            if (pr > 0) {
                int y = GRAPH_CY + LINE_W + pr;

                if (y > GRAPH_Y + GRAPH_H - LINE_W)
                    y = GRAPH_Y + GRAPH_H - LINE_W;
                DrawRectangle(bx, y, bw, LINE_W, kPeak);
            }
        }
    }
    {
        const int px = 2 * VIS_PANEL_W;
        const float cx = (float)VIS_CX(px);

        for (int r = TRACKER_WF_ROWS - 1; r >= 0; r--) {
            const float scale = 1.0f - (float)r * 0.062f;
            const int baseY = (int)(932.0f - (float)r * 18.4f + 0.5f);
            const float halfW = 264.0f * scale;
            const float light =
                0.34f + 0.66f * (1.0f - (float)r /
                                           (float)(TRACKER_WF_ROWS - 1));
            const float spacing = (2.0f * halfW) / (float)(TRACKER_EQ_BANDS - 1);
            int bw = (int)(spacing * 0.62f);

            if (bw < 4) bw = 4;
            for (int b = 0; b < TRACKER_EQ_BANDS; b++) {
                const float xw =
                    ((float)b - (float)(TRACKER_EQ_BANDS - 1) * 0.5f) /
                    ((float)(TRACKER_EQ_BANDS - 1) * 0.5f);
                const int bx = (int)(cx + xw * halfW + 0.5f);
                float v = g.wf_hist[r][b];
                int h;

                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;
                h = (int)(v * 96.0f * scale + 0.5f);
                if (h > 0) {
                    const Color c = dim_color(spectrum_color(v), light);

                    DrawRectangle(bx - bw / 2, baseY - h, bw, h, c);
                    DrawRectangle(bx - bw / 2, baseY - h, bw, LINE_W,
                                  dim_color(kPeak, light));
                }
            }
        }
    }
}

static void
draw_waterfall_wire(void)
{
    Vector2 pts[TRACKER_EQ_BANDS];
    const int px = 2 * VIS_PANEL_W;
    const float cx = (float)VIS_CX(px);

    for (int r = TRACKER_WF_ROWS - 1; r >= 0; r--) {
        const float scale = 1.0f - (float)r * 0.062f;
        const int baseY = (int)(932.0f - (float)r * 18.4f + 0.5f);
        const float halfW = 264.0f * scale;
        const float light =
            0.34f + 0.66f * (1.0f - (float)r / (float)(TRACKER_WF_ROWS - 1));
        const Color lc = dim_color(r == 0 ? kPeak : kCyan, light * 0.9f);

        for (int b = 0; b < TRACKER_EQ_BANDS; b++) {
            const float xw =
                ((float)b - (float)(TRACKER_EQ_BANDS - 1) * 0.5f) /
                ((float)(TRACKER_EQ_BANDS - 1) * 0.5f);
            const int bx = (int)(cx + xw * halfW + 0.5f);
            float v = g.wf_hist[r][b];
            int h;

            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            h = (int)(v * 96.0f * scale + 0.5f);
            pts[b] = (Vector2){ (float)bx, (float)(baseY - h) };
        }
        draw_polyline_thick(pts, TRACKER_EQ_BANDS, LINE_W, lc);
    }
    DrawLineEx((Vector2){ (float)(px + 32), 928.0f },
               (Vector2){ (float)(px + VIS_PANEL_W - 36), 928.0f },
               LINE_W, kGrid);
}

static void
draw_cell(int x, int y, const tracker_cell *c)
{
    char text[24];

    snprintf(text, sizeof(text), "%s %s %s", c->note, c->smp, c->fx);
    DrawText(text, x, y, FONT_BODY, kText);
}

static void
draw_tab_bar(void)
{
    for (int i = 0; i < TAB_COUNT; i++) {
        const int tx = 8 + i * 176;
        const int tw = 168;
        const int active = (i == g.active_tab);
        const int lw = MeasureText(kTabNames[i], FONT_BODY);
        const int lx = tx + (tw - lw) / 2;

        DrawRectangle(tx, 4, tw, 68, active ? kPanelHead : kPanel);
        if (active)
            DrawRectangle(tx, 4, tw, 8, kAccent);
        DrawText(kTabNames[i], lx, 16, FONT_BODY, active ? kPeak : kText);
    }
}

static void
draw_panel_frame(const char *heading)
{
    DrawRectangle(32, 88, 1856, 968, kPanel);
    DrawRectangleLinesEx((Rectangle){ 32, 88, 1856, 968 }, LINE_W, kGrid);
    DrawRectangle(36, 92, 1848, 64, kPanelHead);
    DrawText(heading, 56, 104, FONT_BODY, kAccent);
    DrawLineEx((Vector2){ 32, 160 }, (Vector2){ 1888, 160 }, LINE_W, kGrid);
}

static void
fb_update_display(void)
{
    if (g.fb_root == 0) {
        snprintf(g.fb_display, sizeof(g.fb_display), "/");
    } else if (g.fb_root == 1) {
        if (g.fb_rel[0])
            snprintf(g.fb_display, sizeof(g.fb_display), "Bundled/%s", g.fb_rel);
        else
            snprintf(g.fb_display, sizeof(g.fb_display), "Bundled/");
    } else {
        if (g.fb_rel[0])
            snprintf(g.fb_display, sizeof(g.fb_display), "Saves/%s", g.fb_rel);
        else
            snprintf(g.fb_display, sizeof(g.fb_display), "Saves/");
    }
}

static void
draw_file_panel(void)
{
    char head[256];
    char path_disp[72];
    const size_t plen = strlen(g.fb_display);
    const char *p = g.fb_display;

    if (plen > 64u)
        p += plen - 64u;
    snprintf(path_disp, sizeof(path_disp), "%.64s", p);
    snprintf(head, sizeof(head), "FILE  %s", path_disp);
    draw_panel_frame(head);

    if (g.fb_count == 0) {
        DrawText(g.fb_status[0] ? g.fb_status : "empty directory",
                 72, 224, FONT_BODY, kText);
    } else {
        for (int row = 0; row < FB_VISIBLE_ROWS; row++) {
            const int idx = g.fb_scroll + row;
            const FbEntry *e;
            const int y = 176 + row * 64;
            char line[FB_NAME + 2];

            if (idx >= g.fb_count)
                break;
            e = &g.fb_entries[idx];
            if (idx == g.fb_sel)
                DrawRectangle(44, y - 8, 1832, 60, kRow);
            snprintf(line, sizeof(line), "%s%s", e->name,
                     e->is_dir ? "/" : "");
            if (strlen(line) > 60u)
                line[60] = '\0';
            DrawText(line, 72, y, FONT_BODY,
                     (idx == g.fb_sel) ? kPeak : (e->is_dir ? kCyan : kText));
            if (!e->is_dir) {
                char sz[16];

                snprintf(sz, sizeof(sz), "%uK",
                         (unsigned)((e->size + 1023u) / 1024u));
                DrawText(sz, 1696, y, FONT_BODY, kDimText);
            }
        }
        if (g.fb_count > FB_VISIBLE_ROWS) {
            const int trackh = 768;
            int thumb = (FB_VISIBLE_ROWS * trackh) / g.fb_count;
            int pos = (g.fb_sel * trackh) / g.fb_count;

            if (thumb < 32) thumb = 32;
            if (pos + thumb > trackh) pos = trackh - thumb;
            DrawRectangle(1864, 184 + pos, 12, thumb, kAccent);
        }
    }
    DrawText(g.fb_status, 56, 984, FONT_BODY, kDimText);
    DrawText("D-PAD SELECT   A OPEN/PLAY   B BACK", 856, 984, FONT_BODY, kText);
}

static void
draw_song_panel(const tracker_position *pos, int loaded)
{
    char line[256];

    draw_panel_frame("SONG");
    if (!loaded) {
        DrawText("No track loaded", 64, 200, FONT_BODY, kText);
    } else {
        snprintf(line, sizeof(line), "Title: %s", g.title);
        DrawText(line, 64, 200, FONT_BODY, kPeak);
        snprintf(line, sizeof(line),
                 "Orders: %u   Patterns: %u   Channels: %u   Rows: %u",
                 (unsigned)g.song.song_length, (unsigned)g.song.patterns,
                 (unsigned)g.song.channels, (unsigned)g.song.rows);
        DrawText(line, 64, 296, FONT_BODY, kText);
        snprintf(line, sizeof(line), "Position: order %u  row %u  tick %u",
                 (unsigned)pos->order, (unsigned)pos->row,
                 (unsigned)pos->tick);
        DrawText(line, 64, 392, FONT_BODY, kText);
        snprintf(line, sizeof(line), "Tempo: BPM %u  Speed %u  State: %s",
                 (unsigned)pos->bpm, (unsigned)pos->speed,
                 pos->playing ? "PLAY" : "STOP");
        DrawText(line, 64, 488, FONT_BODY, kText);
    }
    DrawText("B BACK", 64, 984, FONT_BODY, kDimText);
}

static void
draw_status_panel(void)
{
    char line[256];
    const char *bk = g.audio_ready ? "raylib" : "none";

    draw_panel_frame("STATUS");
    snprintf(line, sizeof(line), "Backend: %s   Blocks: %u   Clips: %u",
             bk, (unsigned)g.stats.blocks, (unsigned)g.stats.clips);
    DrawText(line, 64, 200, FONT_BODY, kText);
    snprintf(line, sizeof(line), "Max: %u us   Late: %u   Underruns: %u",
             (unsigned)g.stats.max_us, (unsigned)g.stats.late,
             (unsigned)g.stats.underruns);
    DrawText(line, 64, 296, FONT_BODY, kText);
    snprintf(line, sizeof(line), "FPS: %d   UI: %u   AUD: %u",
             GetFPS(), (unsigned)g.cpu_permille,
             (unsigned)g.stats.audio_cpu_permille);
    DrawText(line, 64, 392, FONT_BODY, kText);
    snprintf(line, sizeof(line),
             "Channels: v%u/%u/%u/%u   active %u/%u/%u/%u",
             (unsigned)g.channels[0].volume, (unsigned)g.channels[1].volume,
             (unsigned)g.channels[2].volume, (unsigned)g.channels[3].volume,
             (unsigned)g.channels[0].active, (unsigned)g.channels[1].active,
             (unsigned)g.channels[2].active, (unsigned)g.channels[3].active);
    DrawText(line, 64, 488, FONT_BODY, kText);
    DrawText("B BACK", 64, 984, FONT_BODY, kDimText);
}

static void
draw_help_panel(void)
{
    draw_panel_frame("HELP");
    DrawText("LB / RB  : select top tab", 64, 200, FONT_BODY, kText);
    DrawText("A (Cross) : open selected tab / play file in browser",
             64, 296, FONT_BODY, kText);
    DrawText("B (Circle) : back in panel / stop playback", 64, 392, FONT_BODY,
             kText);
    DrawText("Start  : start playback", 64, 488, FONT_BODY, kText);
    DrawText("D-pad up/down  : move file selection", 64, 584, FONT_BODY,
             kText);
    DrawText("Overlay menu  : quit game", 64, 680, FONT_BODY, kText);
    DrawText("B BACK", 64, 984, FONT_BODY, kDimText);
}

static void
draw_open_panel(const tracker_position *pos, int loaded)
{
    switch (g.active_tab) {
    case 0: draw_file_panel(); break;
    case 1: draw_song_panel(pos, loaded); break;
    case 2: draw_status_panel(); break;
    default: draw_help_panel(); break;
    }
}

static void
draw_main(void)
{
    char hdr[128];

    draw_tab_bar();
    if (g.eng.loaded) {
        snprintf(hdr, sizeof(hdr), "%.16s %u/%u T%u B%u S%u",
                 g.title, (unsigned)g.pos.order, (unsigned)g.pos.row,
                 (unsigned)g.pos.tick, (unsigned)g.pos.bpm,
                 (unsigned)g.pos.speed);
    } else {
        snprintf(hdr, sizeof(hdr), "METracker load failed");
    }
    DrawText(hdr, 720, 16, FONT_BODY, kText);
    DrawText(g.pos.playing ? "PLAY" : "STOP", 1752, 16, FONT_BODY,
             g.pos.playing ? kMeter : kAccent);
    DrawRectangle(0, 76, SCRW, LINE_W, kGrid);

    for (int c = 0; c <= 4; c++)
        DrawRectangle(96 + c * 448, 80, LINE_W, 576, kGrid);
    for (int r = 0; r <= 8; r++)
        DrawRectangle(96, 80 + r * 72, 1792, LINE_W, kGrid);
    {
        const uint32_t page = (g.pos.row & ~7u);
        const int hl = (int)(g.pos.row - page);

        if (g.eng.loaded && hl >= 0 && hl < 8)
            DrawRectangle(96, 80 + hl * 72, 1792, 72, kRow);
        for (int r = 0; r < TRACKER_VIEW_ROWS; r++) {
            char num[16];
            const uint32_t row = page + (uint32_t)r;

            if (!g.eng.loaded || row >= g.eng.cell_rows)
                continue;
            snprintf(num, sizeof(num), "%03u", (unsigned)row);
            DrawText(num, 20, 96 + r * 72, FONT_BODY,
                     (r == hl) ? kAccent : kText);
            if (!g.eng.have_cells)
                continue;
            for (uint32_t ch = 0; ch < g.eng.cell_channels &&
                                  ch < TRACKER_CHANNELS; ch++) {
                draw_cell(112 + (int)ch * 448, 96 + r * 72,
                          &g.eng.cells[row * TRACKER_CHANNELS + ch]);
            }
        }
    }
    for (uint32_t ch = 0; ch < g.song.channels && ch < TRACKER_CHANNELS; ch++) {
        const int mx = 500 + (int)ch * 448;
        const uint32_t level = (g.channels[ch].volume * 8u + 63u) / 64u;

        for (int s = 0; s < 8; s++) {
            const int sy = 100 + (7 - s) * 68;
            Color c = kGridDim;

            if ((uint32_t)s < level) {
                c = (s >= 7) ? kRed : ((s >= 5) ? kAccent : kMeter);
                if (!g.channels[ch].active)
                    c = dim_color(c, 0.55f);
            }
            DrawRectangle(mx, sy, 20, 56, c);
        }
    }

    draw_visualizer_chrome();
    draw_visualizer_lines();
    draw_visualizer_bars();
    draw_waterfall_wire();

    draw_meter(16, 1008, "UI", g.cpu_permille, 1, kAccent);
    draw_meter(656, 1008, "AUD", g.stats.audio_cpu_permille, 1, kMeter);
    draw_meter(1296, 1008, "DSP", g.stats.me_load_permille, 0, kMeter);

    {
        char status[192];
        const char *bk = g.audio_ready ? "raylib" : "no-audio";

        snprintf(status, sizeof(status),
                 "%s  blk %u  max %uus  fps %d  tick %u",
                 bk, (unsigned)g.stats.blocks, (unsigned)g.stats.max_us,
                 GetFPS(), (unsigned)g.pos.tick);
        DrawText(status, 16, 956, FONT_BODY, kText);
        DrawText("LB/RB=TAB  A=OPEN", 1432, 956, FONT_BODY, kHintText);
    }
}

static void
draw_error_screen(void)
{
    char msg[96];

    snprintf(msg, sizeof(msg), "%.72s", g.error);
    DrawText("METracker", 680, 400, FONT_TITLE, kAccent);
    DrawText(msg, 120, 560, FONT_BODY, kText);
    DrawText("A: OPEN FILES   OVERLAY MENU: QUIT", 240, 760, FONT_BODY,
             kGrid);
    DrawText("Place .xm/.mod modules under resources/mods/ or the saves mods folder",
             160, 840, FONT_BODY, kDimText);
}

/* ── File browser ───────────────────────────────────────────────────────── */

static int
fb_name_cmp(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;

        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int
fb_entry_before(const FbEntry *a, const FbEntry *b)
{
    if (a->is_dir != b->is_dir)
        return a->is_dir > b->is_dir;
    return fb_name_cmp(a->name, b->name) < 0;
}

static void
fb_root_path(char *dst, size_t cap)
{
    const char *root = (g.fb_root == 1) ? g.install_root : g.saves_root;

    if (g.fb_rel[0])
        path_join(dst, cap, root, g.fb_rel);
    else
        snprintf(dst, cap, "%s", root);
}

static void
fb_refresh(void)
{
    char root[512];
    DIR *dir;
    int guard = 0;

    fb_update_display();
    g.fb_count = 0;
    g.fb_sel = 0;
    g.fb_scroll = 0;
    g.fb_status[0] = '\0';

    if (g.fb_root == 0) {
        snprintf(g.fb_entries[0].name, FB_NAME, "Bundled");
        g.fb_entries[0].size = 0;
        g.fb_entries[0].is_dir = 1;
        snprintf(g.fb_entries[1].name, FB_NAME, "Saves");
        g.fb_entries[1].size = 0;
        g.fb_entries[1].is_dir = 1;
        g.fb_count = 2;
        snprintf(g.fb_status, sizeof(g.fb_status), "2 items");
        return;
    }
    fb_root_path(root, sizeof(root));
    dir = opendir(root);
    if (dir == NULL) {
        snprintf(g.fb_status, sizeof(g.fb_status), "cannot open %.120s", root);
        PLAYOS_LOG_W(TAG, "browser cannot open %s: %s", root, strerror(errno));
        return;
    }
    for (;;) {
        struct dirent *de = readdir(dir);
        char full[700];
        struct stat st;
        int is_dir;

        if (de == NULL)
            break;
        if (++guard > 2048)
            break;
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        path_join(full, sizeof(full), root, de->d_name);
        if (stat(full, &st) != 0)
            continue;
        is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
        if (!is_dir && !ends_with_ci(de->d_name, ".xm") &&
            !ends_with_ci(de->d_name, ".mod"))
            continue;
        if (g.fb_count >= FB_MAX)
            continue;
        {
            size_t n = strlen(de->d_name);
            if (n >= FB_NAME) n = FB_NAME - 1u;
            memcpy(g.fb_entries[g.fb_count].name, de->d_name, n);
            g.fb_entries[g.fb_count].name[n] = '\0';
        }
        g.fb_entries[g.fb_count].size =
            is_dir ? 0u : (uint32_t)st.st_size;
        g.fb_entries[g.fb_count].is_dir = (uint8_t)is_dir;
        g.fb_count++;
    }
    closedir(dir);
    PLAYOS_LOG_I(TAG, "browser scan %s: %d item%s", root, g.fb_count,
                 (g.fb_count == 1) ? "" : "s");
    for (int i = 1; i < g.fb_count; i++) {
        const FbEntry key = g.fb_entries[i];
        int j = i - 1;

        while (j >= 0 && fb_entry_before(&key, &g.fb_entries[j])) {
            g.fb_entries[j + 1] = g.fb_entries[j];
            j--;
        }
        g.fb_entries[j + 1] = key;
    }
    snprintf(g.fb_status, sizeof(g.fb_status), "%d item%s", g.fb_count,
             (g.fb_count == 1) ? "" : "s");
}

static int
fb_go_parent(void)
{
    size_t n;
    char *slash;

    if (g.fb_root == 0)
        return 0;
    if (g.fb_rel[0] == '\0') {
        g.fb_root = 0;
        fb_refresh();
        return 1;
    }
    n = strlen(g.fb_rel);
    while (n > 0u && g.fb_rel[n - 1u] == '/')
        g.fb_rel[--n] = '\0';
    slash = strrchr(g.fb_rel, '/');
    if (slash != NULL)
        *slash = '\0';
    else
        g.fb_rel[0] = '\0';
    fb_refresh();
    return 1;
}

static void
fb_open_entry(int idx)
{
    const FbEntry *e;
    char full[700];
    char err[192];

    if (idx < 0 || idx >= g.fb_count)
        return;
    e = &g.fb_entries[idx];
    if (g.fb_root == 0) {
        g.fb_root = (idx == 0) ? 1 : 2;
        g.fb_rel[0] = '\0';
        PLAYOS_LOG_I(TAG, "browser enter %s", g.fb_root == 1 ? "Bundled" : "Saves");
        fb_refresh();
        return;
    }
    if (e->is_dir) {
        const size_t rel_len = strlen(g.fb_rel);
        const size_t name_len = strlen(e->name);

        if (rel_len + name_len + 2u < sizeof(g.fb_rel)) {
            if (rel_len > 0u)
                snprintf(g.fb_rel + rel_len, sizeof(g.fb_rel) - rel_len,
                         "/%s", e->name);
            else
                snprintf(g.fb_rel, sizeof(g.fb_rel), "%s", e->name);
            fb_refresh();
        }
        return;
    }
    fb_root_path(full, sizeof(full));
    if (full[0] != '\0' && full[strlen(full) - 1u] != '/') {
        const size_t n = strlen(full);

        if (n + strlen(e->name) + 2u < sizeof(full))
            snprintf(full + n, sizeof(full) - n, "/%s", e->name);
    } else {
        const size_t n = strlen(full);

        if (n + strlen(e->name) + 1u < sizeof(full))
            snprintf(full + n, sizeof(full) - n, "%s", e->name);
    }
    if (engine_load(full, err, sizeof(err)) == 0) {
        engine_sync_state();
        engine_start();
        engine_sync_state();
        g.fatal = 0;
        g.error[0] = '\0';
        g.panel_open = 0;
        snprintf(g.fb_status, sizeof(g.fb_status), "loaded %.80s", e->name);
        PLAYOS_LOG_I(TAG, "browser loaded %s", full);
    } else {
        snprintf(g.fb_status, sizeof(g.fb_status), "load failed: %.100s", err);
        PLAYOS_LOG_W(TAG, "browser load failed: %s", err);
        if (!g.eng.loaded) {
            g.fatal = 1;
            snprintf(g.error, sizeof(g.error), "%.160s", err);
        }
    }
}

/* Reopen the audio device after s2idle: the kernel resets the HDA/CS35L41
 * hardware on wake, so an already-open PCM stream goes silent. */
static void
audio_reopen(void)
{
    if (g.audio_ready) {
        if (g.stream_valid) {
            StopAudioStream(g.stream);
            UnloadAudioStream(g.stream);
        }
        CloseAudioDevice();
    }
    g.stream = (AudioStream){ 0 };
    g.audio_ready = 0;
    g.stream_valid = 0;
    g.stream_paused = 0;

    InitAudioDevice();
    g.audio_ready = IsAudioDeviceReady() ? 1 : 0;
    if (!g.audio_ready) {
        PLAYOS_LOG_W(TAG, "audio device unavailable after resume");
        return;
    }
    SetAudioStreamBufferSizeDefault(AUDIO_CHUNK_FRAMES);
    g.stream = LoadAudioStream(SAMPLE_RATE, 16, 2);
    if (IsAudioStreamValid(g.stream)) {
        g.stream_valid = 1;
        SetAudioStreamVolume(g.stream, 1.0f);
    }
    if (g.stream_valid && g.eng.loaded && g.eng.playing) {
        audio_push_chunk();
        audio_push_chunk();
        PlayAudioStream(g.stream);
    }
    PLAYOS_LOG_I(TAG, "audio device reopened after resume");
}

/* ── Input and lifecycle ────────────────────────────────────────────────── */

static void
handle_lifecycle(PlayOSLifecycleEvent ev, int *running)
{
    PLAYOS_LOG_I("lifecycle", "event: %s", lifecycle_name(ev));
    switch (ev) {
    case PLAYOS_LIFECYCLE_TERMINATE:
        *running = 0;
        break;
    case PLAYOS_LIFECYCLE_BACKGROUND:
    case PLAYOS_LIFECYCLE_SUSPEND:
        g.suspended = 1;
        if (g.stream_valid && IsAudioStreamPlaying(g.stream)) {
            PauseAudioStream(g.stream);
            g.stream_paused = 1;
        }
        break;
    case PLAYOS_LIFECYCLE_FOREGROUND:
        g.suspended = 0;
        if (g.stream_valid && g.stream_paused) {
            ResumeAudioStream(g.stream);
            g.stream_paused = 0;
        }
        break;
    case PLAYOS_LIFECYCLE_RESUME:
        g.suspended = 0;
        audio_reopen();
        break;
    }
}

static void
handle_input(void)
{
    const int gp = 0;
    const int connected = IsGamepadAvailable(gp);
    int press_lb = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_TRIGGER_1);
    int press_rb = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
    int press_a = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    int press_b = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    int press_up = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_UP);
    int press_down = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_LEFT_FACE_DOWN);
    int press_start = connected &&
        IsGamepadButtonPressed(gp, GAMEPAD_BUTTON_MIDDLE_RIGHT);

    if (IsKeyPressed(KEY_Q)) press_lb = 1;
    if (IsKeyPressed(KEY_E)) press_rb = 1;
    if (IsKeyPressed(KEY_Z)) press_a = 1;
    if (IsKeyPressed(KEY_X)) press_b = 1;
    if (IsKeyPressed(KEY_UP)) press_up = 1;
    if (IsKeyPressed(KEY_DOWN)) press_down = 1;
    if (IsKeyPressed(KEY_ENTER)) press_start = 1;

    if (g.fatal) {
        if (press_a) {
            g.fatal = 0;
            g.panel_open = 1;
            g.active_tab = 0;
            g.fb_root = 0;
            g.fb_rel[0] = '\0';
            fb_refresh();
        }
        return;
    }

    if (press_lb)
        g.active_tab = (g.active_tab + TAB_COUNT - 1) % TAB_COUNT;
    if (press_rb)
        g.active_tab = (g.active_tab + 1) % TAB_COUNT;
    if ((press_lb || press_rb) && g.panel_open && g.active_tab == 0)
        fb_refresh();

    if (g.panel_open) {
        if (g.active_tab == 0) {
            if (press_up && g.fb_sel > 0) {
                g.fb_sel--;
                if (g.fb_sel < g.fb_scroll)
                    g.fb_scroll = g.fb_sel;
            }
            if (press_down && g.fb_sel + 1 < g.fb_count) {
                g.fb_sel++;
                if (g.fb_sel >= g.fb_scroll + FB_VISIBLE_ROWS)
                    g.fb_scroll = g.fb_sel - FB_VISIBLE_ROWS + 1;
            }
            if (press_a)
                fb_open_entry(g.fb_sel);
            if (press_b) {
                if (!fb_go_parent())
                    g.panel_open = 0;
            }
        } else if (press_b) {
            g.panel_open = 0;
        }
    } else {
        if (press_a) {
            g.panel_open = 1;
            if (g.active_tab == 0) {
                g.fb_root = 0;
                g.fb_rel[0] = '\0';
                fb_refresh();
            }
        }
        if (press_b && g.eng.playing) {
            engine_stop();
            engine_sync_state();
        }
    }
    if (press_start) {
        if (g.eng.loaded && !g.eng.playing) {
            engine_start();
            engine_sync_state();
        }
    }
}

static uint64_t
mono_ns(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint64_t
proc_ns(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void
sample_cpu(void)
{
    const uint64_t now_wall = mono_ns();
    const uint64_t now_run = proc_ns();

    if (g.cpu_wall_last != 0u && now_wall > g.cpu_wall_last &&
        now_run >= g.cpu_run_last) {
        const uint64_t d = now_run - g.cpu_run_last;
        const uint64_t w = now_wall - g.cpu_wall_last;
        uint64_t p = d * 1000u / w;

        if (p > 1000u) p = 1000u;
        g.cpu_permille = (uint32_t)p;
    }
    g.cpu_wall_last = now_wall;
    g.cpu_run_last = now_run;
}

static void
log_root_summary(const char *label, const char *path)
{
    DIR *d = opendir(path);
    int n = 0;

    if (d == NULL) {
        PLAYOS_LOG_W(TAG, "root %s %s unavailable: %s", label, path,
                     strerror(errno));
        return;
    }
    while (readdir(d) != NULL)
        n++;
    closedir(d);
    PLAYOS_LOG_I(TAG, "root %s %s: %d entries", label, path, n);
}

static void
setup_roots(void)
{
    const char *install = playos_storage_get_install_path();
    const char *saves = playos_storage_get_saves_path();

    if (install != NULL && install[0] != '\0')
        snprintf(g.install_root, sizeof(g.install_root), "%s/resources/mods",
                 install);
    else
        snprintf(g.install_root, sizeof(g.install_root), "resources/mods");
    if (saves != NULL && saves[0] != '\0')
        snprintf(g.saves_root, sizeof(g.saves_root), "%s/mods", saves);
    else
        snprintf(g.saves_root, sizeof(g.saves_root), "saves/mods");
    mkdir_p(g.saves_root);
}

static void
load_startup_module(void)
{
    char path[800];
    char err[192];
    const char *names[3] = { "demo.xm", "demo.mod", NULL };

    for (int i = 0; names[i] != NULL; i++) {
        path_join(path, sizeof(path), g.install_root, names[i]);
        if (access(path, R_OK) != 0)
            continue;
        if (engine_load(path, err, sizeof(err)) == 0) {
            engine_sync_state();
            engine_start();
            engine_sync_state();
            return;
        }
        g.fatal = 1;
        snprintf(g.error, sizeof(g.error), "%.160s", err);
        PLAYOS_LOG_E(TAG, "startup module failed: %s", err);
        return;
    }
    g.fatal = 1;
    snprintf(g.error, sizeof(g.error), "demo module missing under %.120s",
             g.install_root);
    PLAYOS_LOG_E(TAG, "%s", g.error);
}

int
main(void)
{
    int running = 1;
    double last_cpu = 0.0;
    double last_fps = 0.0;

    memset(&g, 0, sizeof(g));
    signal(SIGTERM, handle_terminate_signal);
    signal(SIGINT, handle_terminate_signal);
    InitWindow(SCRW, SCRH, "METracker");
    SetTextureFilter(GetFontDefault().texture, TEXTURE_FILTER_POINT);

    InitAudioDevice();
    g.audio_ready = IsAudioDeviceReady() ? 1 : 0;
    if (g.audio_ready) {
        SetAudioStreamBufferSizeDefault(AUDIO_CHUNK_FRAMES);
        g.stream = LoadAudioStream(SAMPLE_RATE, 16, 2);
        if (IsAudioStreamValid(g.stream)) {
            g.stream_valid = 1;
            SetAudioStreamVolume(g.stream, 1.0f);
        }
    }
    if (!g.stream_valid)
        PLAYOS_LOG_W(TAG, "audio device unavailable — rendering headless");

    setup_roots();
    log_root_summary("bundled", g.install_root);
    log_root_summary("saves", g.saves_root);
    g.fb_root = 0;
    g.fb_rel[0] = '\0';
    fb_refresh();
    load_startup_module();

    PLAYOS_LOG_I(TAG, "METracker starting (sdk %u, install=%s)",
                 (unsigned)playos_system_api_version(), g.install_root);
    g.last_perf_log = GetTime();
    last_cpu = GetTime();
    last_fps = GetTime();

    while (running) {
        PlayOSLifecycleEvent ev;

        if (g.terminate_requested) {
            running = 0;
            break;
        }
        if (g.suspended) {
            if (playos_lifecycle_wait(&ev, -1) != 1)
                continue;
            handle_lifecycle(ev, &running);
            continue;
        }
        while (playos_lifecycle_poll(&ev) == 1) {
            handle_lifecycle(ev, &running);
            if (!running)
                break;
        }
        if (!running)
            break;
        if (g.suspended)
            continue;

        handle_input();
        audio_pump();

        {
            double dt = (double)GetFrameTime();
            int steps = 0;

            if (dt < 0.0) dt = 0.0;
            if (dt > 0.25) dt = 0.25;
            g.logic_acc += dt;
            while (g.logic_acc >= 1.0 / 60.0 && steps < 4) {
                engine_sync_state();
                visualizer_update();
                g.logic_acc -= 1.0 / 60.0;
                steps++;
            }
            if (g.logic_acc > 0.25)
                g.logic_acc = 0.0;
        }

        {
            const double now = GetTime();

            if (now - last_cpu >= 0.5) {
                sample_cpu();
                last_cpu = now;
            }
            if (now - last_fps >= 0.5) {
                if (g.fps_count < MAX_FPS_SAMPLES)
                    g.fps_samples[g.fps_count++] = GetFPS();
                last_fps = now;
            }
            if (now - g.last_perf_log >= 5.0) {
                g.last_perf_log = now;
                PLAYOS_LOG_I("perf",
                             "fps=%d blocks=%u max_us=%u clips=%u row=%u order=%u track=%s",
                             GetFPS(), (unsigned)g.stats.blocks,
                             (unsigned)g.stats.max_us,
                             (unsigned)g.stats.clips, (unsigned)g.pos.row,
                             (unsigned)g.pos.order,
                             g.eng.loaded ? g.title : "-");
            }
        }

        BeginDrawing();
        ClearBackground(kBg);
        if (g.fatal) {
            draw_error_screen();
        } else {
            draw_main();
            if (g.panel_open)
                draw_open_panel(&g.pos, g.eng.loaded);
        }
        EndDrawing();
    }

    engine_unload();
    if (g.stream_valid)
        UnloadAudioStream(g.stream);
    if (g.audio_ready)
        CloseAudioDevice();
    CloseWindow();
    PLAYOS_LOG_I(TAG, "METracker exiting");
    return 0;
}
