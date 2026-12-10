#include "sdl_game.h"

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <string.h>

#ifdef XTR_WITH_REPLAY
int xtr_replay_main(int argc, char **argv);
#endif

static bool separator(char ch) { return ch == '/' || ch == '\\'; }

static char *join(const char *directory, const char *name)
{
    const size_t size = strlen(directory);
    char *path = NULL;
    if (SDL_asprintf(&path, "%s%s%s", directory, size && !separator(directory[size - 1]) ? "/" : "", name) < 0)
        return NULL;
    return path;
}

static char *sibling(const char *path, const char *name)
{
    size_t end = strlen(path);
    while (end && separator(path[end - 1])) --end;
    while (end && !separator(path[end - 1])) --end;
    char *result = NULL;
    if (SDL_asprintf(&result, "%.*s%s", (int)end, path, name) < 0) return NULL;
    return result;
}

static bool window_limit(const char *s, unsigned *limit)
{
    if (!*s) return false;
    unsigned n = 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return false;
        n = n * 10u + (unsigned)(*s - '0');
        if (n > 50000) return false;
    }
    *limit = n;
    return true;
}

static void game_error(const XtrGame *g, const XtrGameError *error)
{
    switch (error->kind) {
    case XTR_GAME_FAULT:
        fprintf(stderr, "%s at $%08x\n", error->detail, error->address);
        xtr_game_save_crash(g, error->detail, true, error->address);
        break;
    case XTR_GAME_READ_FAULT: case XTR_GAME_WRITE_FAULT:
        fprintf(stderr, "Unexpected FrontEnd memory access at $%08x\n", error->address);
        xtr_game_save_crash(g, error->kind == XTR_GAME_READ_FAULT ? "Invalid guest read" : "Invalid guest write",
                            true, error->address);
        break;
    default:
        fprintf(stderr, "%s\n", error->detail);
        xtr_game_save_crash(g, error->detail, false, 0);
        break;
    }
}

static int play(int argc, char **argv, bool bundled, unsigned limit, XtrAspect aspect, XtrDrawDistance distance,
                bool smooth, bool fixed_rate, unsigned render_hz)
{
    char *program = NULL, *assets = NULL, *art = NULL, *race = NULL, *packed = NULL, *save = NULL;
    int result = 1;
    if (bundled) {
        const char *base = SDL_GetBasePath();
        if (!base) {
            fprintf(stderr, "Find bundled XTR data - %s\n", SDL_GetError());
            goto done;
        }
        program = join(base, "data/FrontEnd.xtrp");
        assets = join(base, "data/assets");
        art = join(base, "data/art");
    } else {
        program = SDL_strdup(argv[1]);
        assets = SDL_strdup(argv[2]);
        art = SDL_strdup(argv[3]);
    }
    if (program) race = sibling(program, "Race.xtrp");
    if (assets) packed = sibling(assets, "packed");
    if (!program || !assets || !art || !race || !packed) {
        fputs("Out of memory building XTR data paths\n", stderr);
        goto done;
    }
    if (argc == 1 || argc == 4) {
        save = SDL_GetPrefPath("Retro Foundry", "XTR");
        if (!save) fprintf(stderr, "Could not locate XTR's save directory - %s\n", SDL_GetError());
    }
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    const Uint64 entropy = (Uint64)now ^ SDL_GetPerformanceCounter();
    const XtrGamePaths paths = {program, race, assets, packed, art, save ? save : ""};
    XtrGameError error;
    XtrGame *game = xtr_game_open(&paths, (uint32_t)(entropy ^ (entropy >> 32)), 0, &error);
    if (!game) game_error(NULL, &error);
    else {
        game->renderer.distance = distance;
        const XtrSdlRunResult played = xtr_sdl_play(game, limit, aspect, smooth, fixed_rate, render_hz);
        if (game->error.kind) game_error(game, &game->error);
        else if (played.status != XTR_SDL_RUN_OK) {
            const char *problem = played.status == XTR_SDL_RUN_CREATE_ERROR ? "Create XTR display" :
                                  played.status == XTR_SDL_RUN_PRESENT_ERROR ? "Present chunky XTR frame" :
                                  "Run XTR game field";
            char detail[512];
            snprintf(detail, sizeof detail, "%s - %s", problem, played.detail);
            fprintf(stderr, "%s\n", detail);
            xtr_game_save_crash(game, detail, false, 0);
        } else result = 0;
        xtr_game_close(game);
    }
done:
    SDL_free(save);
    SDL_free(packed);
    SDL_free(race);
    SDL_free(art);
    SDL_free(assets);
    SDL_free(program);
    return result;
}

int main(int argc, char **argv)
{
    SDL_SetMainReady();
    if (argc >= 5 && (!strcmp(argv[4], "--replay") || !strcmp(argv[4], "--controller-probe"))) {
#ifdef XTR_WITH_REPLAY
        return xtr_replay_main(argc, argv);
#else
        fputs("Build with --with-replay or --test to enable the replay and controller probes.\n", stderr);
        return 2;
#endif
    }
    XtrAspect aspect = {XTR_ASPECT_AUTO, 0, 0};
    XtrDrawDistance distance = XTR_DRAW_FULL;
    bool smooth = true, fixed_rate = false;
    unsigned render_hz = 0;
    for (int at = 1; at < argc;) {
        if (!strcmp(argv[at], "--aspect")) {
            if (at + 1 >= argc || !xtr_aspect_parse(argv[at + 1], &aspect) ||
                !xtr_aspect_columns(aspect, XTR_CHUNKY_WIDTH, XTR_CHUNKY_HEIGHT)) {
                fputs("Invalid XTR aspect. Use auto, original, or a ratio within the canvas limit.\n", stderr);
                return 2;
            }
        } else if (!strcmp(argv[at], "--draw-distance")) {
            if (at + 1 < argc && !strcmp(argv[at + 1], "full")) distance = XTR_DRAW_FULL;
            else if (at + 1 < argc && !strcmp(argv[at + 1], "extended")) distance = XTR_DRAW_EXTENDED;
            else if (at + 1 < argc && !strcmp(argv[at + 1], "original")) distance = XTR_DRAW_ORIGINAL;
            else {
                fputs("Invalid XTR draw distance. Use full, extended or original.\n", stderr);
                return 2;
            }
        } else if (!strcmp(argv[at], "--refresh")) {
            if (at + 1 >= argc || (strcmp(argv[at + 1], "60") && strcmp(argv[at + 1], "original") &&
                                   strcmp(argv[at + 1], "auto"))) {
                fputs("Invalid XTR refresh. Use auto, 60 or original.\n", stderr);
                return 2;
            }
            smooth = strcmp(argv[at + 1], "original") != 0;
            fixed_rate = !strcmp(argv[at + 1], "60");
            render_hz = fixed_rate ? 60 : 0;
        } else if (!strcmp(argv[at], "--render-hz")) {
            if (at + 1 >= argc || !window_limit(argv[at + 1], &render_hz)) {
                fputs("Invalid XTR render rate. Use a number, or 0 for uncapped.\n", stderr);
                return 2;
            }
            smooth = fixed_rate = true;
        } else {
            ++at;
            continue;
        }
        memmove(argv + at, argv + at + 2, (size_t)(argc - at - 1) * sizeof *argv);
        argc -= 2;
    }
    const bool bundled_limit = argc == 3 && !strcmp(argv[1], "--window-frames");
    const bool explicit_limit = argc == 6 && !strcmp(argv[4], "--window-frames");
    const bool bundled = argc == 1 || bundled_limit;
    const bool limited = bundled_limit || explicit_limit;
    if (!bundled && argc != 4 && !explicit_limit) {
        fputs("Usage: xtr_frontend [FrontEnd.xtrp ASSET_DIR ART_DIR] [--window-frames N] "
              "[--aspect auto|original|W:H] [--draw-distance full|extended|original] "
              "[--refresh auto|60|original] [--render-hz N (0 uncapped)]\n", stderr);
        return 2;
    }
    unsigned limit = 0;
    if (limited && !window_limit(argv[argc - 1], &limit)) {
        fputs("Invalid XTR window field limit\n", stderr);
        return 2;
    }
    return play(argc, argv, bundled, limit, aspect, distance, smooth, fixed_rate, render_hz);
}
