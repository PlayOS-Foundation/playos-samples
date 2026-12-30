/*
 * sdk-reference — a minimal PlayOS game built entirely with the PlayOS SDK.
 *
 * One source for all three SDK profiles:
 *   device    musl cross toolchain, raylib PLATFORM_PLAYOS, real libplayos
 *   desktop   host gcc, raylib's desktop backend, the libplayos host shim
 *   emulator  the device build, run in the PlayOS QEMU image
 *
 * It exercises the public libplayos surface a real game needs — system
 * identity, lifecycle, controller input, per-game storage and structured
 * logging — while rendering an animated scene, so every profile can be
 * validated end to end. See README.md.
 *
 * SPDX-License-Identifier: MIT
 */
#include <raylib.h>
#include <playos/playos.h>
#ifdef PLAYOS_HAVE_PERF
#define PLAYOS_PERF_IMPLEMENTATION
#include <playos_perf.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define REFERENCE_VERSION "1.0.3"
#define SESSION_FILE      "sessions.txt"

#define QUALITY_POLL_INTERVAL_S 1.0
#define QUALITY_PARTICLE_HIGH     2000
#define QUALITY_PARTICLE_BALANCED 1000
#define QUALITY_PARTICLE_LOW       500
#define QUALITY_PARTICLE_MAX      QUALITY_PARTICLE_HIGH
#define QUALITY_MAX_REFRESH_HZ    120.0

typedef struct {
    float x;
    float y;
    float vx;
    float vy;
} ReferenceParticle;

typedef struct {
    int                   running;
    int                   backgrounded;
    long                  frames;
    unsigned              sessions;
    char                  last_event[32];
    char                  saves_path[512];
    int                   controller_connected;
    PlayOSControllerState controller;

    /* Sprint 125: cached power/thermal/display state, refreshed at <=1 Hz. */
    PlayOSGameQuality     quality;
    PlayOSPerfProfile     active_profile;
    PlayOSThermalState    thermal_state;
    PlayOSPowerState      power_state;
    int                   battery_percent;
    PlayOSDisplayInfo     display;
    int                   have_display;
    double                refresh_hz;
    double                frame_cap_ms;
    int                   target_fps;
    double                last_poll_time;
    unsigned              poll_count;

    /* Fixed-capacity workload scaled by the quality recommendation. */
    unsigned              rng;
    ReferenceParticle     particles[QUALITY_PARTICLE_MAX];
} ReferenceState;

static ReferenceState g; /* one mutable state struct per process */

static const char *quality_name(PlayOSGameQuality q)
{
    switch (q) {
    case PLAYOS_QUALITY_LOW:      return "LOW";
    case PLAYOS_QUALITY_BALANCED: return "BALANCED";
    case PLAYOS_QUALITY_HIGH:     return "HIGH";
    }
    return "UNKNOWN";
}

static const char *profile_name(PlayOSPerfProfile p)
{
    switch (p) {
    case PLAYOS_PERF_BALANCED:    return "BALANCED";
    case PLAYOS_PERF_POWER_SAVE:  return "POWER_SAVE";
    case PLAYOS_PERF_PERFORMANCE: return "PERFORMANCE";
    }
    return "UNKNOWN";
}

static const char *thermal_name(PlayOSThermalState t)
{
    switch (t) {
    case PLAYOS_THERMAL_NORMAL:   return "NORMAL";
    case PLAYOS_THERMAL_WARM:     return "WARM";
    case PLAYOS_THERMAL_HOT:      return "HOT";
    case PLAYOS_THERMAL_CRITICAL: return "CRITICAL";
    }
    return "UNKNOWN";
}

static const char *power_state_name(PlayOSPowerState p)
{
    switch (p) {
    case PLAYOS_POWER_STATE_ON_BATTERY: return "BATTERY";
    case PLAYOS_POWER_STATE_CHARGING:   return "CHARGING";
    case PLAYOS_POWER_STATE_CHARGED:    return "CHARGED";
    case PLAYOS_POWER_STATE_UNKNOWN:    return "UNKNOWN";
    }
    return "UNKNOWN";
}

static int quality_particle_count(PlayOSGameQuality q)
{
    if (q == PLAYOS_QUALITY_HIGH)
        return QUALITY_PARTICLE_HIGH;
    if (q == PLAYOS_QUALITY_BALANCED)
        return QUALITY_PARTICLE_BALANCED;
    return QUALITY_PARTICLE_LOW;
}

/* Refresh-aware frame cap: HIGH = native refresh, BALANCED capped at ~60 fps,
 * LOW capped at ~30 fps; no display info / <30 Hz falls back to 60 Hz. */
static double quality_frame_cap_ms(PlayOSGameQuality q, const PlayOSDisplayInfo *d,
                                   int have_d)
{
    double hz = (have_d && d->refresh_rate >= 30.0f) ? (double)d->refresh_rate : 60.0;
    double native_ms;

    if (hz > QUALITY_MAX_REFRESH_HZ)
        hz = QUALITY_MAX_REFRESH_HZ;
    native_ms = 1000.0 / hz;
    if (q == PLAYOS_QUALITY_HIGH)
        return native_ms;
    if (q == PLAYOS_QUALITY_BALANCED)
        return native_ms < 16.666 ? 16.666 : native_ms;
    return native_ms < 33.333 ? 33.333 : native_ms;
}

static unsigned next_rand(void)
{
    g.rng = g.rng * 1664525u + 1013904223u;
    return g.rng;
}

static void init_particles(void)
{
    int w = GetScreenWidth();
    int h = GetScreenHeight();
    int i;

    if (w <= 0)
        w = 1280;
    if (h <= 0)
        h = 720;
    g.rng = 0x1250C0DEu;
    for (i = 0; i < QUALITY_PARTICLE_MAX; i++) {
        g.particles[i].x = (float)(next_rand() % 1000u) / 1000.0f * (float)w;
        g.particles[i].y = (float)(next_rand() % 1000u) / 1000.0f * (float)h;
        g.particles[i].vx = ((float)(next_rand() % 2001u) - 1000.0f) / 1000.0f * 90.0f;
        g.particles[i].vy = ((float)(next_rand() % 2001u) - 1000.0f) / 1000.0f * 90.0f;
    }
}

static void update_particles(double dt)
{
    int count = quality_particle_count(g.quality);
    int w = GetScreenWidth();
    int h = GetScreenHeight();
    int i;

    if (dt > 0.05)
        dt = 0.05;
    for (i = 0; i < count; i++) {
        ReferenceParticle *p = &g.particles[i];
        p->x += (float)(p->vx * dt);
        p->y += (float)(p->vy * dt);
        if (p->x < 0.0f) { p->x = 0.0f; p->vx = -p->vx; }
        if (p->x > (float)w) { p->x = (float)w; p->vx = -p->vx; }
        if (p->y < 0.0f) { p->y = 0.0f; p->vy = -p->vy; }
        if (p->y > (float)h) { p->y = (float)h; p->vy = -p->vy; }
    }
}

static void draw_particles(void)
{
    int count = quality_particle_count(g.quality);
    Color c = { 120, 180, 255, 110 };
    int i;

    for (i = 0; i < count; i++)
        DrawCircleV((Vector2){ g.particles[i].x, g.particles[i].y }, 2.0f, c);
}

/* Poll power/display at most once per second and cache the tier + display info.
 * playos_power_get_info() is 1 s cached in libplayos; display_get_info() is not. */
static void poll_power_and_display(void)
{
    PlayOSPowerInfo p;
    PlayOSDisplayInfo d;
    PlayOSGameQuality q = PLAYOS_QUALITY_BALANCED;
    PlayOSPerfProfile prev_profile = g.active_profile;
    PlayOSThermalState prev_thermal = g.thermal_state;
    PlayOSPowerState prev_state = g.power_state;
    PlayOSGameQuality prev_quality = g.quality;
    int prev_battery = g.battery_percent;
    int prev_have_display = g.have_display;
    double prev_refresh = g.refresh_hz;
    double hz;
    int fps;
    int have_power = 0;
    int have_display = 0;

    if (playos_power_get_quality_recommendation(&q) != 0)
        q = PLAYOS_QUALITY_BALANCED;
    if (playos_power_get_info(&p) == 0)
        have_power = 1;
    if (playos_display_get_info(&d) == 0)
        have_display = 1;

    g.quality = q;
    if (have_power) {
        g.active_profile = p.active_profile;
        g.thermal_state = p.thermal_state;
        g.power_state = p.power_state;
        g.battery_percent = p.battery_percent;
    } else {
        g.active_profile = PLAYOS_PERF_BALANCED;
        g.thermal_state = PLAYOS_THERMAL_NORMAL;
        g.power_state = PLAYOS_POWER_STATE_UNKNOWN;
        g.battery_percent = -1;
    }
    if (have_display) {
        g.display = d;
        g.have_display = 1;
    } else {
        g.have_display = 0;
    }

    hz = (g.have_display && g.display.refresh_rate >= 30.0f)
             ? (double)g.display.refresh_rate
             : 60.0;
    if (hz > QUALITY_MAX_REFRESH_HZ)
        hz = QUALITY_MAX_REFRESH_HZ;
    g.refresh_hz = hz;
    g.frame_cap_ms = quality_frame_cap_ms(g.quality, &g.display, g.have_display);
    fps = (int)(1000.0 / g.frame_cap_ms + 0.5);
    if (fps < 1)
        fps = 1;

    if (g.poll_count == 0 || fps != g.target_fps ||
        q != prev_quality || g.active_profile != prev_profile ||
        g.thermal_state != prev_thermal || g.power_state != prev_state ||
        g.battery_percent != prev_battery ||
        g.have_display != prev_have_display || g.refresh_hz != prev_refresh) {
        SetTargetFPS(fps);
        g.target_fps = fps;
        PLAYOS_LOG_I("power",
                     "quality %s profile %s thermal %s power %s battery %d%% "
                     "display %s %.1f Hz cap %.1f ms target %d fps particles %d",
                     quality_name(g.quality), profile_name(g.active_profile),
                     thermal_name(g.thermal_state), power_state_name(g.power_state),
                     g.battery_percent, g.have_display ? "EDID" : "fallback",
                     g.refresh_hz, g.frame_cap_ms, g.target_fps,
                     quality_particle_count(g.quality));
    }
    g.poll_count++;
}

static const char *event_name(PlayOSLifecycleEvent e)
{
    switch (e) {
    case PLAYOS_LIFECYCLE_FOREGROUND: return "FOREGROUND";
    case PLAYOS_LIFECYCLE_BACKGROUND: return "BACKGROUND";
    case PLAYOS_LIFECYCLE_SUSPEND:    return "SUSPEND";
    case PLAYOS_LIFECYCLE_RESUME:     return "RESUME";
    case PLAYOS_LIFECYCLE_TERMINATE:  return "TERMINATE";
    }
    return "UNKNOWN";
}

/* How many times the reference has been run, persisted with the API's
 * atomic write so the lifetime story is exercised too. */
static void load_session_count(void)
{
    if (g.saves_path[0] == '\0')
        return;

    char path[600];
    snprintf(path, sizeof(path), "%s/%s", g.saves_path, SESSION_FILE);

    FILE *f = fopen(path, "r");
    if (!f)
        return;

    unsigned long n = 0;
    if (fscanf(f, "%lu", &n) == 1)
        g.sessions = (unsigned)n;
    fclose(f);
}

static void save_session_count(void)
{
    if (g.saves_path[0] == '\0')
        return;

    char path[600];
    char text[32];
    int len = snprintf(text, sizeof(text), "%u\n", g.sessions);
    snprintf(path, sizeof(path), "%s/%s", g.saves_path, SESSION_FILE);

    if (playos_storage_atomic_write(path, text, (size_t)len) != 0)
        PLAYOS_LOG_W("save", "could not write %s", path);
}

static void handle_lifecycle(void)
{
    PlayOSLifecycleEvent ev;

    while (playos_lifecycle_poll(&ev) == 1) {
        snprintf(g.last_event, sizeof(g.last_event), "%s", event_name(ev));
        PLAYOS_LOG_I("lifecycle", "event: %s", event_name(ev));

        switch (ev) {
        case PLAYOS_LIFECYCLE_FOREGROUND:
            g.backgrounded = 0;
            break;
        case PLAYOS_LIFECYCLE_BACKGROUND:
            /* Hidden behind the overlay or the shell: stop rendering. */
            g.backgrounded = 1;
            break;
        case PLAYOS_LIFECYCLE_SUSPEND:
            save_session_count();
            g.backgrounded = 1;
            break;
        case PLAYOS_LIFECYCLE_RESUME:
            g.backgrounded = 0;
            break;
        case PLAYOS_LIFECYCLE_TERMINATE:
            save_session_count();
            g.running = 0;
            break;
        }
    }
}

static void draw_hud(void)
{
    int y = 16;
    const int step = 22;

    DrawText(TextFormat("PlayOS SDK Reference %s", REFERENCE_VERSION), 16, y, 20, RAYWHITE);
    y += step + 6;
    DrawText(TextFormat("api_version %u   os %s", (unsigned)playos_system_api_version(),
                        playos_system_os_version()),
             16, y, 18, (Color){ 160, 200, 255, 255 });
    y += step;
    DrawText(TextFormat("device: %s", playos_system_device_model()), 16, y, 18, SKYBLUE);
    y += step;
    DrawText(TextFormat("gpu: %s", playos_system_gpu_description()), 16, y, 18, SKYBLUE);
    y += step;
    DrawText(TextFormat("saves: %s", g.saves_path[0] ? g.saves_path : "(unavailable)"),
             16, y, 18, GRAY);
    y += step;
    DrawText(TextFormat("runs %u   frames %ld   event %s",
                        g.sessions, g.frames, g.last_event),
             16, y, 18, LIGHTGRAY);
    y += step;
    DrawText(TextFormat("controller: %s%s", g.controller_connected ? "connected" : "none",
                        g.controller_connected
                            ? (playos_input_button_down(&g.controller, PLAYOS_BUTTON_SOUTH)
                                   ? "   [A]" : "")
                            : ""),
             16, y, 18, g.controller_connected ? GREEN : ORANGE);
    y += step;
    DrawText(TextFormat("quality: %s   profile: %s   thermal: %s",
                        quality_name(g.quality), profile_name(g.active_profile),
                        thermal_name(g.thermal_state)),
             16, y, 18, (Color){ 140, 230, 170, 255 });
    y += step;
    DrawText(TextFormat("power: %s %d%%   display: %s %.1f Hz   cap %.1f ms (%d fps, %d particles)",
                        power_state_name(g.power_state), g.battery_percent,
                        g.have_display ? "EDID" : "fallback", g.refresh_hz,
                        g.frame_cap_ms, g.target_fps,
                        quality_particle_count(g.quality)),
             16, y, 18, (Color){ 160, 200, 255, 255 });
    y += step + 6;
    DrawText("D-pad/sticks move the marker   B exits", 16, y, 16, DARKGRAY);
    DrawFPS(GetScreenWidth() - 90, 16);
}

int main(void)
{
    memset(&g, 0, sizeof(g));
    g.running = 1;
    snprintf(g.last_event, sizeof(g.last_event), "none");

    PLAYOS_LOG_I("boot", "sdk-reference %s starting (libplayos %u, os %s)",
                 REFERENCE_VERSION,
                 (unsigned)playos_system_api_version(),
                 playos_system_os_version());

    if (playos_system_api_version() != (uint32_t)PLAYOS_API_VERSION)
        PLAYOS_LOG_W("boot", "API mismatch: runtime %u, headers %u",
                     (unsigned)playos_system_api_version(),
                     (unsigned)PLAYOS_API_VERSION);

    const char *saves = playos_storage_get_saves_path();
    if (saves) {
        snprintf(g.saves_path, sizeof(g.saves_path), "%s", saves);
        load_session_count();
        PLAYOS_LOG_I("save", "saves at %s (%u previous run(s), %lld bytes free)",
                     g.saves_path, g.sessions,
                     (long long)playos_storage_free_bytes());
    } else {
        PLAYOS_LOG_W("save", "no saves path available");
    }
    g.sessions++;

    InitWindow(1280, 720, "PlayOS SDK Reference");
    SetTargetFPS(60);
    g.target_fps = 60;
    g.last_poll_time = -1.0;
    g.poll_count = 0;
    init_particles();
    double last_frame_time = GetTime();

    while (g.running && !WindowShouldClose()) {
        handle_lifecycle();

        if (g.backgrounded) {
            /* Lifecycle contract: near-zero CPU while hidden. The PlayOS
             * backend does not feed WindowShouldClose, so a terminate only
             * arrives through handle_lifecycle(). */
            WaitTime(0.05);
            last_frame_time = GetTime();
            g.last_poll_time = -1.0;
            continue;
        }

        double now = GetTime();
        if (g.last_poll_time < 0.0 || (now - g.last_poll_time) >= QUALITY_POLL_INTERVAL_S) {
            poll_power_and_display();
            g.last_poll_time = now;
        }

        g.controller_connected = playos_input_controller_connected();
        if (g.controller_connected)
            (void)playos_input_get_controller_state(&g.controller);

        /* This sample treats B as exit so a device-only tester can leave it;
         * a real game is free to use B however it likes (it is not reserved). */
        if (g.controller_connected &&
            playos_input_button_down(&g.controller, PLAYOS_BUTTON_EAST))
            g.running = 0;

        float t = (float)GetTime();
        float cx = (float)GetScreenWidth() * 0.5f;
        float cy = (float)GetScreenHeight() * 0.5f;

        if (g.controller_connected) {
            cx += g.controller.axes[PLAYOS_AXIS_LEFT_X] * 240.0f;
            cy += g.controller.axes[PLAYOS_AXIS_LEFT_Y] * 160.0f;
        }

        update_particles((double)GetFrameTime());

        BeginDrawing();
        ClearBackground((Color){ 20, 41, 76, 255 });

        draw_particles();
        for (int i = 0; i < 7; i++) {
            float phase = t * 0.8f + (float)i * 0.6f;
            Rectangle r = { cx, cy, 90.0f + (float)i * 12.0f, 90.0f + (float)i * 12.0f };
            Vector2 origin = { r.width * 0.5f, r.height * 0.5f };
            Color c = { (unsigned char)(255 - i * 28),
                        (unsigned char)(120 + i * 18),
                        (unsigned char)(76 + i * 22), 200 };
            DrawRectanglePro(r, origin, phase * 57.2958f, c);
            DrawRectangleLinesEx(r, 1.0f, (Color){ 230, 235, 245, 90 });
        }

        DrawCircleV((Vector2){ cx, cy }, 8.0f, ORANGE);
        draw_hud();
        EndDrawing();

        g.frames++;
#ifdef PLAYOS_HAVE_PERF
        {
            double now = GetTime();
            double dt_ms = (now - last_frame_time) * 1000.0;
            last_frame_time = now;
            playos_perf_frame(dt_ms);
        }
#endif
    }

    save_session_count();
    CloseWindow();
    PLAYOS_LOG_I("exit", "sdk-reference exiting after %ld frames", g.frames);
    return 0;
}
