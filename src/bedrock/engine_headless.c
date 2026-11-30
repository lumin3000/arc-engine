#include "engine_headless.h"
#include "engine_host.h"
#include "engine_state.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static atomic_int exit_status = -1;

int engine_surface_width(void) { return window_w; }
int engine_surface_height(void) { return window_h; }
float engine_surface_dpi_scale(void) { return 1.0f; }
bool engine_is_headless(void) { return true; }
sg_backend engine_shader_backend(void) { return SG_BACKEND_METAL_MACOS; }

sg_environment engine_surface_environment(void) {
    return (sg_environment){.defaults = {
        .color_format = SG_PIXELFORMAT_BGRA8,
        .depth_format = SG_PIXELFORMAT_DEPTH_STENCIL,
        .sample_count = 1,
    }};
}

sg_swapchain engine_surface_swapchain(void) {
    sg_environment_defaults defaults = engine_surface_environment().defaults;
    return (sg_swapchain){.width = window_w, .height = window_h,
        .color_format = defaults.color_format, .depth_format = defaults.depth_format,
        .sample_count = defaults.sample_count};
}

void engine_host_request_quit(int code) {
    if (code != 0) {
        atomic_store(&exit_status, code);
    } else {
        int running = -1;
        atomic_compare_exchange_strong(&exit_status, &running, 0);
    }
}
void engine_host_toggle_fullscreen(void) {
    fputs("[host] fullscreen requires a window\n", stderr);
    exit(EXIT_FAILURE);
}
const char *engine_host_clipboard_string(void) {
    fputs("[host] clipboard requires a window\n", stderr);
    exit(EXIT_FAILURE);
}

static int64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

int engine_headless_run(void (*init)(void), void (*frame)(void), void (*cleanup)(void)) {
    long hz = 60;
    const char *value = getenv("ARC_HEADLESS_HZ");
    if (value) {
        char *end;
        hz = strtol(value, &end, 10);
        if (*end || end == value || hz < 1 || hz > 1000) {
            fprintf(stderr, "[host] ARC_HEADLESS_HZ must be an integer from 1 to 1000\n");
            return EXIT_FAILURE;
        }
    }
    fprintf(stderr, "[host] headless %dx%d %ld Hz\n", window_w, window_h, hz);
    init();
    int64_t next = now_ns();
    while (atomic_load(&exit_status) < 0) {
        frame();
        next += 1000000000 / hz;
        int64_t now = now_ns();
        if (now >= next) {
            next = now;
        } else {
            int64_t wait = next - now;
            struct timespec delay = {wait / 1000000000, wait % 1000000000};
            while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
        }
    }
    cleanup();
    return atomic_load(&exit_status);
}
