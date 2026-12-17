#include "amiga_audio.h"
#include "frame_memory.h"

#include <clib/alib_protos.h>
#include <cybergraphx/cybergraphics.h>
#include <devices/inputevent.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <intuition/intuition.h>
#include <libraries/asl.h>
#include <libraries/lowlevel.h>
#include <proto/asl.h>
#include <proto/cybergraphics.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/lowlevel.h>
#include <proto/timer.h>
#include <utility/hooks.h>

#include <stdio.h>
#include <string.h>

unsigned int __stack_size = 256 * 1024;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *CyberGfxBase, *LowLevelBase, *AslBase;
struct Device *TimerBase;

enum {
    FIELD_US = 20000, FIELDS_PER_SECOND = 50, MAX_CATCH_UP = 10,
    MAX_WIDTH = 1920, MAX_HEIGHT = 1200, POINTER_BYTES = 6 * sizeof(UWORD)
};

enum { FLIP_SAFE = 1, FLIP_DISPLAYED = 2 };

typedef struct {
    struct ScreenBuffer *buffer;
    const uint32_t *sky_surface;
    unsigned sky_pitch;
    uint32_t retained_sky[MAX_HEIGHT];
} RtgPage;

typedef struct {
    struct Screen *screen;
    struct Window *window;
    ULONG selected_mode;
    unsigned width, height;
    unsigned fit_width, fit_height, fit_x, fit_y;
    uint16_t menu_column[MAX_WIDTH];
    uint32_t *pixels, *menu;
    UWORD *pointer;
    bool scaled, linear_32, active;
    struct MsgPort *flip_replies;
    RtgPage pages[2];
    unsigned front, pending;
    XtrPixelFormat format;
} RtgDisplay;

typedef struct {
    struct MsgPort *port;
    struct timerequest *request;
    uint64_t start;
    ULONG hz;
} FieldClock;

typedef struct {
    unsigned fields, race_fields, race_frames, skipped_frames, late_fields;
    unsigned race_underruns, race_audio_dropped;
    ULONG elapsed_ms, tick_max_us, render_max_us, upload_max_us;
} PlaybackStats;

typedef enum { PRESENT_ERROR, PRESENT_DRAWN, PRESENT_SKIPPED } PresentResult;

static void finish_flip(RtgDisplay *display, unsigned required)
{
    /* The safe reply releases the old bitmap for drawing. The display
       reply permits another swap. Both belong to the submitted buffer. */
    while (display->pending & required) {
        WaitPort(display->flip_replies);
        struct Message *message;
        while ((message = GetMsg(display->flip_replies))) {
            const struct DBufInfo *info = display->pages[display->front].buffer->sb_DBufInfo;
            if (message == &info->dbi_SafeMessage) display->pending &= ~FLIP_SAFE;
            if (message == &info->dbi_DispMessage) display->pending &= ~FLIP_DISPLAYED;
        }
    }
}

static void free_screen_buffers(RtgDisplay *display)
{
    for (unsigned i = 0; i < 2; ++i) {
        struct ScreenBuffer *buffer = display->pages[i].buffer;
        if (!buffer) continue;
        buffer->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = NULL;
        buffer->sb_DBufInfo->dbi_DispMessage.mn_ReplyPort = NULL;
        FreeScreenBuffer(display->screen, buffer);
        display->pages[i].buffer = NULL;
    }
    if (display->flip_replies) DeleteMsgPort(display->flip_replies);
    display->flip_replies = NULL;
}

static void open_screen_buffers(RtgDisplay *display, ULONG mode, ULONG format)
{
    struct DisplayInfo info = {0};
    if (!GetDisplayInfoData(NULL, (UBYTE *)&info, sizeof info, DTAG_DISP, mode) ||
        !(info.PropertyFlags & DIPF_IS_DBUFFER)) return;
    display->flip_replies = CreateMsgPort();
    if (!display->flip_replies) return;
    display->pages[0].buffer = AllocScreenBuffer(display->screen, NULL, SB_SCREEN_BITMAP);
    if (display->pages[0].buffer)
        display->pages[1].buffer = AllocScreenBuffer(display->screen, NULL, SB_COPY_BITMAP);
    if (!display->pages[1].buffer) {
        free_screen_buffers(display);
        return;
    }
    struct BitMap *back = display->pages[1].buffer->sb_BitMap;
    if (!GetCyberMapAttr(back, CYBRMATTR_ISCYBERGFX) || GetCyberMapAttr(back, CYBRMATTR_PIXFMT) != format) {
        free_screen_buffers(display);
        return;
    }
    display->linear_32 &= GetCyberMapAttr(back, CYBRMATTR_ISLINEARMEM) != 0;
    for (unsigned i = 0; i < 2; ++i) {
        struct DBufInfo *info = display->pages[i].buffer->sb_DBufInfo;
        info->dbi_SafeMessage.mn_ReplyPort = display->flip_replies;
        info->dbi_DispMessage.mn_ReplyPort = display->flip_replies;
    }
}

static PresentResult show_frame(RtgDisplay *display)
{
    if (!display->flip_replies) return PRESENT_DRAWN;
    const unsigned back = display->front ^ 1u;
    finish_flip(display, FLIP_DISPLAYED);
    if (!ChangeScreenBuffer(display->screen, display->pages[back].buffer)) return PRESENT_SKIPPED;
    display->front = back;
    display->pending = FLIP_SAFE | FLIP_DISPLAYED;
    return PRESENT_DRAWN;
}

static ULONG find_mode(unsigned width, unsigned height, unsigned *depth)
{
    const unsigned depths[] = {32, 24, 16, 15};
    for (unsigned i = 0; i < sizeof depths / sizeof depths[0]; ++i) {
        struct TagItem tags[] = {
            {CYBRBIDTG_Depth, depths[i]}, {CYBRBIDTG_NominalWidth, width},
            {CYBRBIDTG_NominalHeight, height}, {TAG_DONE, 0}
        };
        const ULONG id = BestCModeIDTagList(tags);
        if (id != INVALID_ID && IsCyberModeID(id) &&
            GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == width && GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == height &&
            GetCyberIDAttr(CYBRIDATTR_DEPTH, id) == depths[i]) {
            *depth = depths[i];
            return id;
        }
    }
    return INVALID_ID;
}

static const char *open_display_libraries(void)
{
    if (!IntuitionBase) IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    if (!GfxBase) GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!CyberGfxBase) CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if (!IntuitionBase || !GfxBase || !CyberGfxBase) return "XTR needs AmigaOS 3.x and a Picasso96 or CyberGraphX RTG driver";
    return NULL;
}

static bool supported_rtg_mode(ULONG mode)
{
    if (mode == INVALID_ID || !IsCyberModeID(mode)) return false;
    const ULONG width = GetCyberIDAttr(CYBRIDATTR_WIDTH, mode), height = GetCyberIDAttr(CYBRIDATTR_HEIGHT, mode);
    const ULONG depth = GetCyberIDAttr(CYBRIDATTR_DEPTH, mode);
    return width >= XTR_CHUNKY_WIDTH && width <= MAX_WIDTH && height >= XTR_CHUNKY_HEIGHT && height <= MAX_HEIGHT &&
           (depth == 15 || depth == 16 || depth == 24 || depth == 32);
}

static ULONG filter_rtg_mode(struct Hook *hook, APTR requester, APTR mode_id)
{
    (void)hook;
    (void)requester;
    return supported_rtg_mode((ULONG)(uintptr_t)mode_id);
}

static const char *request_rtg_mode(RtgDisplay *display, LONG *width, LONG *height)
{
    display->selected_mode = INVALID_ID;
    AslBase = OpenLibrary("asl.library", 38);
    if (!AslBase) return "Unable to open the ASL screen-mode requester";
    unsigned depth = 32;
    const ULONG initial = find_mode(*width, *height, &depth);
    struct Hook filter = {.h_Entry = (HOOKFUNC)HookEntry, .h_SubEntry = (HOOKFUNC)filter_rtg_mode};
    struct TagItem tags[] = {
        {ASLSM_TitleText, (ULONG)"XTR - Select RTG mode"}, {ASLSM_PositiveText, (ULONG)"Play"},
        {ASLSM_FilterFunc, (ULONG)&filter}, {ASLSM_PropertyMask, 0},
        {ASLSM_MinWidth, XTR_CHUNKY_WIDTH}, {ASLSM_MaxWidth, MAX_WIDTH},
        {ASLSM_MinHeight, XTR_CHUNKY_HEIGHT}, {ASLSM_MaxHeight, MAX_HEIGHT},
        {ASLSM_MinDepth, 15}, {ASLSM_MaxDepth, 32},
        {initial != INVALID_ID ? ASLSM_InitialDisplayID : TAG_IGNORE, initial},
        {ASLSM_InitialDisplayWidth, *width}, {ASLSM_InitialDisplayHeight, *height}, {ASLSM_InitialDisplayDepth, depth},
        {ASLSM_InitialAutoScroll, FALSE}, {TAG_DONE, 0}
    };
    struct ScreenModeRequester *request = AllocAslRequest(ASL_ScreenModeRequest, tags);
    const char *problem = NULL;
    if (!request) problem = "Unable to allocate the ASL screen-mode requester";
    else {
        if (AslRequest(request, NULL)) {
            const ULONG mode = request->sm_DisplayID;
            if (supported_rtg_mode(mode)) {
                display->selected_mode = mode;
                *width = GetCyberIDAttr(CYBRIDATTR_WIDTH, mode);
                *height = GetCyberIDAttr(CYBRIDATTR_HEIGHT, mode);
            } else problem = "The selected RTG screen mode is unavailable";
        } else if (IoErr()) problem = "Unable to display the RTG screen-mode requester";
        FreeAslRequest(request);
    }
    CloseLibrary(AslBase);
    AslBase = NULL;
    return problem;
}

static const char *open_display(RtgDisplay *display, unsigned width, unsigned height)
{
    const char *problem = open_display_libraries();
    if (problem) return problem;
    unsigned depth;
    ULONG mode = display->selected_mode;
    if (mode) {
        if (!supported_rtg_mode(mode)) return "The selected RTG screen mode is unavailable";
        depth = GetCyberIDAttr(CYBRIDATTR_DEPTH, mode);
    } else mode = find_mode(width, height, &depth);
    if (mode == INVALID_ID) return "Enable a 15-bit or higher RTG mode at the requested resolution";
    struct TagItem screen_tags[] = {
        {SA_DisplayID, mode}, {SA_Width, width}, {SA_Height, height}, {SA_Depth, depth},
        {SA_Type, CUSTOMSCREEN}, {SA_Title, (ULONG)"XTR RTG"}, {SA_Quiet, TRUE},
        {SA_ShowTitle, FALSE}, {SA_Draggable, FALSE}, {SA_AutoScroll, FALSE}, {TAG_DONE, 0}
    };
    display->screen = OpenScreenTagList(NULL, screen_tags);
    if (!display->screen || display->screen->Width != width || display->screen->Height != height ||
        !GetCyberMapAttr(display->screen->RastPort.BitMap, CYBRMATTR_ISCYBERGFX))
        return "Unable to open the requested RTG screen";
    struct TagItem window_tags[] = {
        {WA_CustomScreen, (ULONG)display->screen}, {WA_Width, width}, {WA_Height, height},
        {WA_Borderless, TRUE}, {WA_Activate, TRUE}, {WA_RMBTrap, TRUE},
        {WA_IDCMP, IDCMP_RAWKEY | IDCMP_INACTIVEWINDOW | IDCMP_ACTIVEWINDOW}, {TAG_DONE, 0}
    };
    display->window = OpenWindowTagList(NULL, window_tags);
    if (!display->window) return "Unable to open the RTG input window";
    display->active = true;
    display->pointer = AllocMem(POINTER_BYTES, MEMF_CHIP | MEMF_CLEAR);
    if (display->pointer) SetPointer(display->window, display->pointer, 1, 16, 0, 0);
    display->pixels = xtr_frame_alloc((size_t)width * height * sizeof *display->pixels);
    display->menu = xtr_frame_alloc(XTR_CHUNKY_PIXELS * sizeof *display->menu);
    if (!display->pixels || !display->menu) return "Unable to allocate RTG framebuffers in Fast RAM";
    display->width = width;
    display->height = height;
    struct BitMap *bitmap = display->screen->RastPort.BitMap;
    const ULONG format = GetCyberMapAttr(bitmap, CYBRMATTR_PIXFMT);
    display->linear_32 = GetCyberMapAttr(bitmap, CYBRMATTR_ISLINEARMEM) &&
        (format == PIXFMT_ARGB32 || format == PIXFMT_RGBA32 || format == PIXFMT_BGRA32);
    display->format = format == PIXFMT_RGBA32 ? XTR_PIXEL_RGBA :
                      format == PIXFMT_BGRA32 ? XTR_PIXEL_BGRA : XTR_PIXEL_ARGB;
    open_screen_buffers(display, mode, format);
    display->fit_width = height * XTR_CHUNKY_WIDTH / XTR_CHUNKY_HEIGHT;
    if (display->fit_width > width) display->fit_width = width;
    display->fit_height = display->fit_width * XTR_CHUNKY_HEIGHT / XTR_CHUNKY_WIDTH;
    display->fit_x = (width - display->fit_width) / 2;
    display->fit_y = (height - display->fit_height) / 2;
    for (unsigned x = 0; x < display->fit_width; ++x)
        display->menu_column[x] = (uint16_t)(x * XTR_CHUNKY_WIDTH / display->fit_width);
    return NULL;
}

static void close_display(RtgDisplay *display)
{
    finish_flip(display, FLIP_SAFE | FLIP_DISPLAYED);
    xtr_frame_free(display->menu);
    xtr_frame_free(display->pixels);
    if (display->window) CloseWindow(display->window);
    if (display->pointer) FreeMem(display->pointer, POINTER_BYTES);
    free_screen_buffers(display);
    if (display->screen) CloseScreen(display->screen);
    if (CyberGfxBase) CloseLibrary(CyberGfxBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
}

static void scale_menu(RtgDisplay *display)
{
    if (!display->scaled)
        memset(display->pixels, 0, (size_t)display->width * display->height * sizeof *display->pixels);
    uint32_t *dest = display->pixels + display->fit_y * display->width + display->fit_x;
    unsigned previous = XTR_CHUNKY_HEIGHT;
    for (unsigned y = 0; y < display->fit_height; ++y, dest += display->width) {
        const unsigned row = y * XTR_CHUNKY_HEIGHT / display->fit_height;
        if (row == previous) {
            memcpy(dest, dest - display->width, display->fit_width * sizeof *dest);
        } else {
            const uint32_t *src = display->menu + row * XTR_CHUNKY_WIDTH;
            for (unsigned x = 0; x < display->fit_width; ++x) dest[x] = src[display->menu_column[x]];
            previous = row;
        }
    }
}

static uint64_t clock_us(const FieldClock *);

static void record_max(ULONG *peak, uint64_t elapsed)
{
    if (elapsed > *peak) *peak = elapsed <= UINT32_MAX ? (ULONG)elapsed : UINT32_MAX;
}

static PresentResult present(RtgDisplay *display, XtrGame *game, FieldClock *clock, PlaybackStats *stats)
{
    const unsigned width = xtr_game_frame_width(game), height = xtr_game_frame_height(game);
    const uint64_t started = stats ? clock_us(clock) : 0;
    finish_flip(display, FLIP_SAFE);
    RtgPage *page = display->flip_replies ? &display->pages[display->front ^ 1u] : NULL;
    if (game->racing && game->renderer.canvas.pixels && width == display->width && height == display->height) {
        display->scaled = false;
        if (page && display->linear_32) {
            struct BitMap *bitmap = page->buffer->sb_BitMap;
            uint32_t *base = NULL;
            ULONG stride = 0;
            struct TagItem tags[] = {
                {LBMI_BASEADDRESS, (ULONG)&base}, {LBMI_BYTESPERROW, (ULONG)&stride}, {TAG_DONE, 0}
            };
            APTR lock = LockBitMapTagList(bitmap, tags);
            if (lock) {
                const unsigned pitch = stride / sizeof *base;
                const bool direct = base && stride % sizeof *base == 0 && pitch >= width;
                XtrRtgResult result = XTR_RTG_INDEXED;
                if (direct) {
                    /* Any indexed draw or screen activation invalidates retained rows. */
                    if (page->sky_surface != base || page->sky_pitch != pitch)
                        memset(page->retained_sky, 0, height * sizeof page->retained_sky[0]);
                    result = xtr_game_present_rgb(game, base, pitch, (size_t)pitch * height,
                                                  (uint8_t *)display->pixels, (size_t)width * height * sizeof *base,
                                                  display->format, display->active ? page->retained_sky : NULL);
                    page->sky_surface = result == XTR_RTG_DRAWN && display->active ? base : NULL;
                    page->sky_pitch = pitch;
                    if (result == XTR_RTG_INDEXED) {
                        const bool drawn = xtr_game_prepare_motion(game, XTR_RACE_BLEND_ONE) &&
                            xtr_game_compose_format(game, base, pitch, (size_t)pitch * height, display->format);
                        result = drawn ? XTR_RTG_DRAWN : XTR_RTG_ERROR;
                    }
                }
                UnLockBitMap(lock);
                if (result != XTR_RTG_INDEXED) {
                    if (stats) record_max(&stats->render_max_us, clock_us(clock) - started);
                    return result == XTR_RTG_DRAWN ? show_frame(display) : PRESENT_ERROR;
                }
            }
        }
        if (!xtr_game_prepare_motion(game, XTR_RACE_BLEND_ONE) ||
            !xtr_game_compose_frame(game, display->pixels, (size_t)width * height)) return PRESENT_ERROR;
    } else {
        const bool scale = width != display->width || height != display->height;
        if (width != XTR_CHUNKY_WIDTH || height != XTR_CHUNKY_HEIGHT ||
            !xtr_game_compose(game, scale ? display->menu : display->pixels)) return PRESENT_ERROR;
        if (scale) scale_menu(display);
        display->scaled = scale;
    }
    struct RastPort back_port, *target = display->window->RPort;
    if (page) {
        page->sky_surface = NULL;
        InitRastPort(&back_port);
        back_port.BitMap = page->buffer->sb_BitMap;
        target = &back_port;
    }
    const uint64_t upload = stats ? clock_us(clock) : 0;
    const ULONG written = WritePixelArray(display->pixels, 0, 0, display->width * sizeof *display->pixels,
                                         target, 0, 0, display->width, display->height, RECTFMT_ARGB);
    if (stats) {
        record_max(&stats->render_max_us, upload - started);
        record_max(&stats->upload_max_us, clock_us(clock) - upload);
    }
    return written == (ULONG)display->width * display->height ? show_frame(display) : PRESENT_ERROR;
}

static uint64_t clock_value(ULONG *hz)
{
    struct EClockVal now;
    *hz = ReadEClock(&now);
    return (uint64_t)now.ev_hi << 32 | now.ev_lo;
}

static bool open_clock(FieldClock *clock)
{
    clock->port = CreateMsgPort();
    if (!clock->port) return false;
    clock->request = CreateIORequest(clock->port, sizeof *clock->request);
    if (!clock->request || OpenDevice(TIMERNAME, UNIT_MICROHZ, &clock->request->tr_node, 0) != 0) return false;
    TimerBase = clock->request->tr_node.io_Device;
    clock->start = clock_value(&clock->hz);
    return clock->hz != 0;
}

static uint64_t clock_us(const FieldClock *clock)
{
    ULONG hz;
    return (clock_value(&hz) - clock->start) * UINT64_C(1000000) / clock->hz;
}

static void sleep_us(FieldClock *clock, ULONG delay)
{
    clock->request->tr_node.io_Command = TR_ADDREQUEST;
    clock->request->tr_time.tv_secs = 0;
    clock->request->tr_time.tv_micro = delay;
    DoIO(&clock->request->tr_node);
}

static void close_clock(FieldClock *clock)
{
    if (TimerBase) CloseDevice(&clock->request->tr_node);
    if (clock->request) DeleteIORequest(clock->request);
    if (clock->port) DeleteMsgPort(clock->port);
}

static uint16_t joystick(ULONG bits)
{
    return (bits & JPF_JOY_UP ? 1u : 0) | (bits & JPF_JOY_DOWN ? 2u : 0) |
           (bits & JPF_JOY_LEFT ? 4u : 0) | (bits & JPF_JOY_RIGHT ? 8u : 0) |
           (bits & JPF_BUTTON_RED ? XTR_PAD_FIRE : 0) | (bits & JPF_BUTTON_BLUE ? XTR_PAD_EAST : 0) |
           (bits & JPF_BUTTON_GREEN ? 64u : 0) | (bits & JPF_BUTTON_YELLOW ? 128u : 0) |
           (bits & JPF_BUTTON_REVERSE ? XTR_PAD_LEFT_SHOULDER : 0) |
           (bits & JPF_BUTTON_FORWARD ? XTR_PAD_RIGHT_SHOULDER : 0);
}

static bool read_input(RtgDisplay *display, XtrInputFrame *input)
{
    struct Window *window = display->window;
    struct IntuiMessage *message;
    bool quit = (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0;
    while ((message = (struct IntuiMessage *)GetMsg(window->UserPort))) {
        const ULONG type = message->Class;
        const UWORD code = message->Code, qualifiers = message->Qualifier;
        ReplyMsg(&message->ExecMessage);
        if (type == IDCMP_INACTIVEWINDOW) {
            display->active = false;
            display->pages[0].sky_surface = display->pages[1].sky_surface = NULL;
            memset(input, 0, sizeof *input);
        } else if (type == IDCMP_ACTIVEWINDOW) {
            display->active = true;
            display->pages[0].sky_surface = display->pages[1].sky_surface = NULL;
        } else if (display->active && type == IDCMP_RAWKEY) {
            const unsigned raw = code & 0x7f;
            const bool down = !(code & 0x80);
            if (down && raw == 0x10 && (qualifiers & IEQUALIFIER_CONTROL)) quit = true;
            if (raw < sizeof input->key) {
                if (down && raw && !input->key[raw] && !input->pressed_key) input->pressed_key = raw;
                input->key[raw] = down;
            }
        }
    }
    input->navigation = 0;
    input->connected_ports = 0;
    if (!display->active) return !quit;
    const uint8_t *key = input->key;
    input->navigation = key[0x4c] | (key[0x4d] << 1) | (key[0x4f] << 2) | (key[0x4e] << 3) |
        (key[0x40] || key[0x44] || key[0x43] ? XTR_PAD_FIRE : 0) |
        (key[0x45] ? XTR_INPUT_ESCAPE : 0) | (key[0x5f] ? XTR_INPUT_HELP : 0);
    if (LowLevelBase) {
        for (unsigned i = 0; i < 2; ++i) {
            const ULONG port = ReadJoyPort(i);
            const ULONG type = port & JP_TYPE_MASK;
            const bool connected = type == JP_TYPE_GAMECTLR || type == JP_TYPE_JOYSTK;
            input->port[i] = connected ? joystick(port) : 0;
            if (connected) input->connected_ports |= 1u << i;
        }
    }
    input->port[1] |= input->navigation & 31;
    input->navigation |= input->port[1] & 31;
    return !quit;
}

static const char *play(XtrGame *game, RtgDisplay *display, FieldClock *clock, XtrAmigaAudio *audio,
                        unsigned fps, unsigned limit, PlaybackStats *stats)
{
    XtrInputFrame input = {0};
    XtrAmigaAudioStats previous_audio = {0};
    bool race_displayed = false;
    unsigned fields = 0, pace = FIELDS_PER_SECOND - fps;
    const uint64_t start = clock_us(clock);
    uint64_t deadline = start;
    const unsigned present_interval = 1000000u / fps;
    uint64_t next_present = start;
    while (!xtr_game_exited(game) && (!limit || fields < limit)) {
        const uint64_t now = clock_us(clock);
        if (now < deadline) {
            sleep_us(clock, (ULONG)(deadline - now));
            continue;
        }
        if (now - deadline >= MAX_CATCH_UP * FIELD_US) {
            const unsigned missed = (unsigned)((now - deadline) / FIELD_US) - MAX_CATCH_UP + 1;
            deadline += (uint64_t)missed * FIELD_US;
            if (stats) stats->late_fields += missed;
        }
        bool draw = false;
        do {
            if (!read_input(display, &input)) goto finish;
            const uint64_t tick = stats ? clock_us(clock) : 0;
            if (!xtr_game_tick(game, &input)) return "Unable to advance the game";
            input.pressed_key = 0;
            if (audio) xtr_amiga_audio_field(audio, game);
            if (stats) {
                record_max(&stats->tick_max_us, clock_us(clock) - tick);
                const XtrAmigaAudioStats current_audio = xtr_amiga_audio_stats(audio);
                if (game->racing && race_displayed) {
                    stats->race_underruns += current_audio.underruns - previous_audio.underruns;
                    stats->race_audio_dropped += current_audio.dropped - previous_audio.dropped;
                }
                previous_audio = current_audio;
                if (game->racing) ++stats->race_fields;
            }
            if (!game->racing) race_displayed = false;
            deadline += FIELD_US;
            ++fields;
            pace += fps;
            if (pace >= FIELDS_PER_SECOND) {
                pace -= FIELDS_PER_SECOND;
                draw = true;
            }
        } while (deadline <= now && !xtr_game_exited(game) && (!limit || fields < limit));
        if (xtr_game_exited(game)) break;
        if (draw) {
            const uint64_t draw_start = clock_us(clock);
            /* Give the next game field priority while the previous picture
               is still recent. A persistent backlog must still make progress
               on the display. Coalesce it into one present. */
            if (draw_start >= deadline && draw_start < next_present) {
                if (stats) ++stats->skipped_frames;
                continue;
            }
            const PresentResult result = present(display, game, clock, stats && game->racing ? stats : NULL);
            if (result == PRESENT_ERROR) return "Unable to present the RTG frame";
            next_present = draw_start + present_interval;
            if (result == PRESENT_SKIPPED) {
                if (stats) ++stats->skipped_frames;
                continue;
            }
            if (game->racing) race_displayed = true;
            if (stats && game->racing) ++stats->race_frames;
        }
    }
finish:
    if (stats) {
        stats->fields = fields;
        stats->elapsed_ms = (ULONG)((clock_us(clock) - start) / 1000);
    }
    return xtr_game_shutdown(game) ? NULL : "Unable to save game settings";
}

int main(void)
{
    LONG args[6] = {0};
    struct RDArgs *parsed = NULL;
    if (((struct Process *)FindTask(NULL))->pr_CLI) {
        parsed = ReadArgs("WIDTH/K/N,HEIGHT/K/N,FPS/K/N,NOSOUND/S,FRAMES/K/N,STATS/S", args, NULL);
        if (!parsed) {
            PrintFault(IoErr(), "XTR-RTG");
            return RETURN_ERROR;
        }
    }
    LONG width = args[0] ? *(LONG *)args[0] : 640;
    LONG height = args[1] ? *(LONG *)args[1] : 480;
    const bool ask_mode = !args[0] && !args[1] && !args[4];
    const LONG fps = args[2] ? *(LONG *)args[2] : 25;
    const bool sound = !args[3];
    const LONG limit = args[4] ? *(LONG *)args[4] : 0;
    PlaybackStats stats, *measure = args[5] ? &stats : NULL;
    if (parsed) FreeArgs(parsed);
    if (width < XTR_CHUNKY_WIDTH || width > MAX_WIDTH || height < XTR_CHUNKY_HEIGHT || height > MAX_HEIGHT ||
        fps < 1 || fps > FIELDS_PER_SECOND || limit < 0) {
        fputs("XTR-RTG needs WIDTH 320-1920, HEIGHT 256-1200, FPS 1-50 and nonnegative FRAMES\n", stderr);
        return RETURN_ERROR;
    }

    RtgDisplay display = {0};
    FieldClock clock = {0};
    XtrGame *game = NULL;
    XtrAmigaAudio *audio = NULL;
    XtrGameError error = {0};
    const char *problem = NULL;
    if (ask_mode) {
        problem = open_display_libraries();
        if (!problem) problem = request_rtg_mode(&display, &width, &height);
        if (problem || display.selected_mode == INVALID_ID) goto done;
    }
    problem = open_display(&display, width, height);
    if (problem) goto done;
    if (!open_clock(&clock)) {
        problem = "Unable to open timer.device";
        goto done;
    }
    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    const XtrGamePaths paths = {"PROGDIR:data/FrontEnd.xtrp", "PROGDIR:data/Race.xtrp", "PROGDIR:data/assets",
                               "PROGDIR:data/packed", "PROGDIR:data/art", "PROGDIR:save"};
    game = xtr_game_open(&paths, (uint32_t)clock.start, 0, &error);
    if (!game) {
        problem = error.detail;
        goto done;
    }
    if (!xtr_race_configure_canvas(&game->renderer, width, height)) {
        problem = "Unable to allocate the high-resolution race canvas in Fast RAM";
        goto done;
    }
    game->renderer.distance = XTR_DRAW_ORIGINAL;
    game->renderer.smooth = true;
    if (sound) {
        audio = xtr_amiga_audio_open();
        if (!audio) fputs("Audio unavailable. XTR will play silently.\n", stderr);
    }
    stats = (PlaybackStats){0};
    problem = play(game, &display, &clock, audio, fps, limit, measure);
    if (measure) {
        printf("RTG screen buffers %u\n", display.flip_replies ? 2u : 1u);
        printf("Fast RAM flags for staging $%lx, indexed canvas $%lx, race storage $%lx\n",
               TypeOfMem(display.pixels), TypeOfMem(game->renderer.wide_pixels), TypeOfMem(game->storage.race));
        const XtrAmigaAudioStats sound_stats = xtr_amiga_audio_stats(audio);
        printf("XTR %ldx%ld, %lu ms, %u game fields, %u race fields, %u race frames\n",
               width, height, stats.elapsed_ms, stats.fields, stats.race_fields, stats.race_frames);
        printf("Missed fields %u, skipped presents %u. Peak tick %lu us, draw %lu us, upload %lu us\n",
               stats.late_fields, stats.skipped_frames, stats.tick_max_us, stats.render_max_us, stats.upload_max_us);
        printf("%s writes %u, underruns %u, dropped %u, errors %u\n",
               xtr_amiga_audio_name(audio), sound_stats.submitted, sound_stats.underruns, sound_stats.dropped, sound_stats.errors);
        printf("After the first race frame: audio underruns %u, dropped %u\n",
               stats.race_underruns, stats.race_audio_dropped);
    }
    if (game->error.kind) problem = game->error.detail;

done:
    xtr_amiga_audio_close(audio);
    if (LowLevelBase) CloseLibrary(LowLevelBase);
    close_clock(&clock);
    close_display(&display);
    if (problem) {
        fprintf(stderr, "XTR-RTG (%ldx%ld) - %s\n", width, height, problem);
        const bool address = game && (game->error.kind == XTR_GAME_FAULT ||
            game->error.kind == XTR_GAME_READ_FAULT || game->error.kind == XTR_GAME_WRITE_FAULT);
        xtr_game_save_crash(game, problem, address, address ? game->error.address : 0);
    }
    xtr_game_close(game);
    return problem ? RETURN_ERROR : RETURN_OK;
}
