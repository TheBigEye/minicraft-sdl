/*
 * sdl_shim.c - The SDL 2 surface the game uses, implemented on UEFI.
 *
 * Video: the Graphics Output Protocol. The window surface is an in-memory
 * 32-bit XRGB8888 buffer (the shape SDL_GetWindowSurface hands out); the
 * update calls convert it to the mode's pixel layout and Blt it centered on
 * the framebuffer.
 *
 * Input: Simple Text Input is a NON-blocking, press-only stream (ReadKey-
 * Stroke returns EFI_NOT_READY when nothing is pending, and the firmware never
 * reports a release). So key-ups are simulated: the shim keeps a set of held
 * keys, each with a deadline; when the deadline passes with no further event
 * for that key, the key is reported as released. The deadline is long at first
 * (longer than the firmware's ~500 ms initial auto-repeat delay, so a
 * physically held key stays "down" across the gap to its first repeat) and
 * short once repeats are flowing (so a release is reported within ~50 ms).
 * Every firmware event - a press or an auto-repeat - queues a KEYDOWN, which
 * matches SDL's repeat semantics (a held key keeps generating presses).
 *
 * The game is a tight, self-pacing loop with no SDL_Delay, so the shim paces
 * it to ~60 fps from the present call (a firmware Stall, which is real time);
 * without this the app would busy-spin at 100% CPU on bare metal.
 *
 * Clock and console are reached through the hooks uefi_main.c installs.
 */
#include <stdint.h>
#include <stddef.h>

#include "uefi.h"
#include "shim/stdio.h"
#include "shim/stdlib.h"
#include "shim/string.h"
#include "shim/SDL2/SDL.h"

/* Simulated key-up timing. Calibrated against EDK2's keyboard auto-repeat:
 * a ~500 ms initial delay (USBKBD_REPEAT_DELAY) before the first repeat, then
 * repeats every ~20 ms (USBKBD_REPEAT_RATE). The initial deadline must outlast
 * that gap or a held key drops out mid-hold; the repeat deadline stays short
 * so a physical release is reported promptly. */
#define UEFI_KEY_INITIAL_HOLD_US  520000
#define UEFI_KEY_REPEAT_HOLD_US    50000

/* --- global state ----------------------------------------------------------- */

static EFI_SYSTEM_TABLE *s_st;

static EFI_SIMPLE_TEXT_INPUT_PROTOCOL *s_sti;
static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *s_err;   /* StandardError, else ConOut */
static EFI_GRAPHICS_OUTPUT_PROTOCOL *s_gop;

typedef struct {
    int w, h;
    Uint32 *pixels;
    int pitch;
    SDL_PixelFormat format;
    SDL_Surface surface;
    /* framebuffer geometry (window centered on the mode). */
    UINTN off_x, off_y;
    UINTN mode_w, mode_h;
    int shifts_r, shifts_g, shifts_b;
    UINT32 mask_r, mask_g, mask_b;
    /* scratch in the mode's pixel layout, one window-sized buffer. */
    UINT32 *blit_buf;
} s_window_t;

static s_window_t s_win;
static int s_win_ready = 0;

/* event queue (the game polls between ticks; at most a handful in flight) */
#define SHIM_EV_MAX 16
static SDL_Event s_queue[SHIM_EV_MAX];
static size_t s_queue_n = 0;

static char s_error[160];

/* --- small hooks (installed by uefi_main.c) ----------------------------------- */

extern unsigned long long uefi_shim_now_us(void);

/* --- error handling ------------------------------------------------------------- */

const char *SDL_GetError(void) {
    return s_error;
}

static void set_error(const char *msg) {
    snprintf(s_error, sizeof s_error, "%s", msg);
}

int SDL_SetError(const char *fmt, ...) {
    /* The game never calls SDL_SetError with a format; it is provided so
     * that the header's variadic declaration has a definition. */
    (void) fmt;
    set_error("SDL_SetError");
    return -1;
}

/* --- init ------------------------------------------------------------------------ */

int SDL_Init(Uint32 flags) {
    (void) flags;

    if (s_st == 0) {
        set_error("UEFI system table not installed");
        return -1;
    }
    if (s_st->Hdr.Revision < MINICRAFT_MIN_UEFI_REVISION) {
        set_error("firmware older than UEFI 2.9 is not supported");
        return -1;
    }
    return 0;
}

int SDL_InitSubSystem(Uint32 flags) {
    return SDL_Init(flags);
}

void SDL_Quit(void) {
    /* Returning from the app is the exit; the firmware frees the image's
     * pool memory. Nothing to tear down by hand. */
}

void SDL_QuitSubSystem(Uint32 flags) {
    (void) flags;
}

/* --- video driver info -------------------------------------------------------------- */

int SDL_GetNumVideoDrivers(void) {
    return 1;
}

const char *SDL_GetVideoDriver(int index) {
    return (index == 0) ? "UEFI-GOP" : "";
}

const char *SDL_GetCurrentVideoDriver(void) {
    return "UEFI-GOP";
}

const char *SDL_VideoDriverName(void) {
    return "UEFI-GOP";
}

int SDL_SetHint(const char *name, const char *value) {
    (void) name;
    (void) value;
    return 0;
}

/* --- window / surface ----------------------------------------------------------------- */

static int shift_of(UINT32 mask) {
    int s = 0;

    while (s < 31 && (mask & (1U << s)) == 0) {
        s++;
    }
    return s;
}

SDL_Window *SDL_CreateWindow(const char *title, int x, int y,
                             int width, int height, Uint32 flags) {
    EFI_STATUS st;
    UINTN mode_count;
    EFI_GRAPHICS_OUTPUT_MODE_INFO *info;

    (void) x;
    (void) y;
    (void) flags;

    if (s_win_ready) {
        return (SDL_Window *) &s_win;
    }
    if (s_st == 0) {
        set_error("not initialized");
        return 0;
    }

    /* the game only ever makes one window (the LEVELGENTEST diagnostic is
     * compiled out; if it ever runs it re-uses this one). */

    st = s_st->BootServices->LocateProtocol(&GRAPHICS_OUTPUT_PROTOCOL, 0,
                                            (VOID *) &s_gop);
    if (st != EFI_SUCCESS || s_gop == 0) {
        set_error("no Graphics Output Protocol");
        return 0;
    }

    mode_count = s_gop->Mode->MaxMode;
    info = 0;

    /* choose the smallest 32-bit mode that fits the window, else the
     * largest one available. */
    UINTN best = 0;
    UINT64 best_area = 0;
    int best_fits = 0;

    for (UINTN m = 0; m <= mode_count; m++) {
        UINTN size = 0;

        if (s_gop->QueryMode(s_gop, m, &size, 0) != EFI_SUCCESS || size == 0) {
            continue;
        }
        info = (EFI_GRAPHICS_OUTPUT_MODE_INFO *) malloc(size);
        if (info == 0) {
            break;
        }
        if (s_gop->QueryMode(s_gop, m, &size, info) != EFI_SUCCESS) {
            free(info);
            info = 0;
            continue;
        }

        int is32 = (info->PixelInformation.RedMask | info->PixelInformation.GreenMask |
                     info->PixelInformation.BlueMask) != 0 &&
                   ((info->PixelFormat == GopPixelBGRX) ||
                    (info->PixelFormat == GopPixelBGRA) ||
                    (info->PixelFormat == GopPixelRGBX) ||
                    (info->PixelFormat == GopPixelRGBA));
        int fits = (int) info->HorizontalResolution >= width &&
                   (int) info->VerticalResolution >= height;
        UINT64 area = (UINT64) info->HorizontalResolution *
                      info->VerticalResolution;

        if (is32) {
            if (fits && !best_fits) {
                best = m;
                best_area = area;
                best_fits = 1;
            } else if (fits && area < best_area) {
                best = m;
                best_area = area;
            } else if (!fits && !best) {
                best = m;
                best_area = area;
            }
        }
        free(info);
        info = 0;
    }

    if (best == 0 && best_area == 0) {
        set_error("no usable GOP mode");
        return 0;
    }

    st = s_gop->SetMode(s_gop, best);
    if (st != EFI_SUCCESS) {
        set_error("could not set GOP mode");
        return 0;
    }

    {
        UINTN size = 0;

        s_gop->QueryMode(s_gop, best, &size, 0);
        info = (EFI_GRAPHICS_OUTPUT_MODE_INFO *) malloc(size);
        if (info == 0) {
            set_error("out of pool memory (mode info)");
            return 0;
        }
        s_gop->QueryMode(s_gop, best, &size, info);
    }

    s_win.w = width;
    s_win.h = height;
    s_win.pitch = width * 4;
    s_win.pixels = (Uint32 *) malloc((size_t) width * (size_t) height * 4);
    s_win.blit_buf = (UINT32 *) malloc((size_t) width * (size_t) height * 4);
    if (s_win.pixels == 0 || s_win.blit_buf == 0) {
        set_error("out of pool memory (window surface)");
        return 0;
    }
    memset(s_win.pixels, 0, (size_t) width * (size_t) height * 4);

    s_win.mode_w = info->HorizontalResolution;
    s_win.mode_h = info->VerticalResolution;
    s_win.off_x = (s_win.mode_w >= (UINTN) width)
                      ? (s_win.mode_w - (UINTN) width) / 2 : 0;
    s_win.off_y = (s_win.mode_h >= (UINTN) height)
                      ? (s_win.mode_h - (UINTN) height) / 2 : 0;

    s_win.mask_r = info->PixelInformation.RedMask;
    s_win.mask_g = info->PixelInformation.GreenMask;
    s_win.mask_b = info->PixelInformation.BlueMask;
    s_win.shifts_r = shift_of(info->PixelInformation.RedMask);
    s_win.shifts_g = shift_of(info->PixelInformation.GreenMask);
    s_win.shifts_b = shift_of(info->PixelInformation.BlueMask);

    s_win.format.format = 0;      /* the game does not switch on this. */
    s_win.format.palette = 0;     /* 32-bit: no palette, SDL1 paths skip. */
    s_win.format.BitsPerPixel = 32;
    s_win.format.BytesPerPixel = 4;
    s_win.format.Rmask = (Uint8) (8 - s_win.shifts_r);
    s_win.format.Gmask = (Uint8) (8 - s_win.shifts_g);
    s_win.format.Bmask = (Uint8) (8 - s_win.shifts_b);
    s_win.format.Amask = 0;

    s_win.surface.flags = SDL_SWSURFACE | SDL_DOUBLEBUF;
    s_win.surface.format = &s_win.format;
    s_win.surface.pixels = s_win.pixels;
    s_win.surface.w = width;
    s_win.surface.h = height;
    s_win.surface.pitch = s_win.pitch;
    s_win.surface.userdata = 0;
    s_win.surface.audit.lock_count = 0;

    s_win_ready = 1;
    return (SDL_Window *) &s_win;
}

void SDL_SetWindowTitle(SDL_Window *window, const char *title) {
    (void) window;
    (void) title;
}

SDL_Surface *SDL_GetWindowSurface(SDL_Window *window) {
    if (window == 0 || !s_win_ready) {
        set_error("no window");
        return 0;
    }
    return &s_win.surface;
}

/* --- pixels --------------------------------------------------------------------------- */

Uint32 SDL_MapRGB(const SDL_PixelFormat *format, Uint8 r, Uint8 g, Uint8 b) {
    (void) format;
    /* XRGB8888 shape, the layout SDL_GetWindowSurface promises. */
    return ((Uint32) r << 16) | ((Uint32) g << 8) | (Uint32) b;
}

int SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color) {
    int x0, y0, x1, y1;

    if (dst == 0 || rect == 0) {
        return -1;
    }
    x0 = rect->x < 0 ? 0 : rect->x;
    y0 = rect->y < 0 ? 0 : rect->y;
    x1 = rect->x + rect->w > dst->w ? dst->w : rect->x + rect->w;
    y1 = rect->y + rect->h > dst->h ? dst->h : rect->y + rect->h;

    for (int y = y0; y < y1; y++) {
        Uint32 *row = (Uint32 *) ((unsigned char *) dst->pixels + y * dst->pitch);

        for (int x = x0; x < x1; x++) {
            row[x] = color;
        }
    }
    return 0;
}

int SDL_SetPaletteColors(SDL_Palette *palette, const SDL_Color *colors,
                         int firstcolor, int ncolors) {
    (void) colors;
    (void) firstcolor;
    (void) ncolors;
    if (palette == 0) {
        return 0;   /* the window surface has no palette; nothing to do. */
    }
    return -1;
}

/* --- window surface updates --------------------------------------------------------------- */

/* convert one window pixel (XRGB8888) into the mode's layout. */
static UINT32 to_fb(Uint32 px) {
    UINT32 r = (px >> 16) & 0xFF;
    UINT32 g = (px >> 8) & 0xFF;
    UINT32 b = px & 0xFF;

    return ((r << s_win.shifts_r) & s_win.mask_r) |
           ((g << s_win.shifts_g) & s_win.mask_g) |
           ((b << s_win.shifts_b) & s_win.mask_b);
}

/* Copy one dirty window rect to the framebuffer, centered on the mode. */
static int blit_rect(const SDL_Rect *rect) {
    int x0, y0, x1, y1;
    int w, h;
    int same_layout;
    VOID *src;
    UINTN delta;
    UINTN dest_x, dest_y;

    x0 = rect->x < 0 ? 0 : rect->x;
    y0 = rect->y < 0 ? 0 : rect->y;
    x1 = rect->x + rect->w > s_win.w ? s_win.w : rect->x + rect->w;
    y1 = rect->y + rect->h > s_win.h ? s_win.h : rect->y + rect->h;
    if (x1 <= x0 || y1 <= y0) {
        return 0;
    }
    w = x1 - x0;
    h = y1 - y0;

    /* clip to the mode (only possible if no mode fit the window). */
    dest_x = s_win.off_x + (UINTN) x0;
    dest_y = s_win.off_y + (UINTN) y0;
    if (dest_x + (UINTN) w > s_win.mode_w) {
        w = (int) (s_win.mode_w - dest_x);
    }
    if (dest_y + (UINTN) h > s_win.mode_h) {
        h = (int) (s_win.mode_h - dest_y);
    }
    if (w <= 0 || h <= 0) {
        return 0;
    }

    /* BGRX is byte-identical to XRGB8888 in little-endian memory; in that
     * common case the window surface blits straight through. */
    same_layout = (s_win.shifts_r == 16) && (s_win.shifts_g == 8) &&
                  (s_win.shifts_b == 0);

    if (!same_layout) {
        for (int y = y0; y < y1; y++) {
            const Uint32 *src_row = (const Uint32 *)
                ((const unsigned char *) s_win.pixels + (size_t) y * s_win.pitch);

            for (int x = x0; x < x0 + w; x++) {
                s_win.blit_buf[(size_t) (y - y0) * (size_t) w + (size_t) (x - x0)]
                    = to_fb(src_row[x]);
            }
        }
        src = s_win.blit_buf;
        delta = (UINTN) w * 4;
    } else {
        src = (VOID *) ((unsigned char *) s_win.pixels +
                        (size_t) y0 * s_win.pitch + (size_t) x0 * 4);
        delta = (UINTN) s_win.pitch;
    }

    return (s_gop->Blt(s_gop, src, VideoBltBufferToFrameBuffer,
                       0, 0, dest_x, dest_y, (UINTN) w, (UINTN) h, delta)
            == EFI_SUCCESS) ? 0 : -1;
}

/* --- frame pacing --------------------------------------------------------------- */

/* The game runs a tight, self-pacing loop (MAX_FPS = -1, no SDL_Delay). Left
 * to itself it busy-spins at 100% CPU on bare metal. The present call happens
 * once per frame, so this is the natural place to yield: after blitting, sleep
 * out the remainder of a ~60 fps frame budget with the firmware's Stall.
 * Stall is real time, so the game's tick accounting (get_time_us) stays
 * correct; and input was already polled earlier in the frame, so this adds at
 * most one frame of input latency. If a frame ran slower than the budget
 * (heavy scene), no stall happens and the game runs as fast as it can. */
#define UEFI_FRAME_BUDGET_US 16667   /* ~60 fps */
static unsigned long long s_last_present_us = 0;

static void pace_frame(void) {
    unsigned long long now = uefi_shim_now_us();

    if (s_last_present_us != 0 && s_st != 0 && s_st->BootServices != 0) {
        unsigned long long elapsed = now - s_last_present_us;

        if (elapsed < UEFI_FRAME_BUDGET_US) {
            s_st->BootServices->Stall(UEFI_FRAME_BUDGET_US - elapsed);
            now = uefi_shim_now_us();
        }
    }
    s_last_present_us = now;
}

int SDL_UpdateWindowSurfaceRects(SDL_Window *window,
                                 const SDL_Rect *rects, int numrects) {
    int i;

    (void) window;
    if (!s_win_ready || rects == 0 || numrects <= 0) {
        return 0;
    }
    for (i = 0; i < numrects; i++) {
        blit_rect(&rects[i]);
    }
    pace_frame();   /* yield out the rest of this frame's budget. */
    return 0;
}

int SDL_UpdateWindowSurface(SDL_Window *window) {
    SDL_Rect whole;

    whole.x = 0;
    whole.y = 0;
    whole.w = s_win.w;
    whole.h = s_win.h;
    return SDL_UpdateWindowSurfaceRects(window, &whole, 1);
}

/* --- input ------------------------------------------------------------------------------- */

static SDL_Keycode map_char(CHAR16 c) {
    switch (c) {
        case 'w': case 'W': return SDLK_w;
        case 'a': case 'A': return SDLK_a;
        case 's': case 'S': return SDLK_s;
        case '6': return SDLK_6;
        case 'x': case 'X': return SDLK_x;
        case 'c': case 'C': return SDLK_c;
        case 0x09: return SDLK_TAB;        /* tab: the menu key. */
        case 0x0D: return SDLK_RETURN;     /* enter: the menu key. */
        case 0x20: return SDLK_SPACE;      /* space: the attack key. */
        default: return 0;
    }
}

static SDL_Keycode map_scan(UINT16 code) {
    switch (code) {
        case EFI_SCAN_CODE_UP: return SDLK_UP;
        case EFI_SCAN_CODE_DOWN: return SDLK_DOWN;
        case EFI_SCAN_CODE_RIGHT: return SDLK_RIGHT;
        case EFI_SCAN_CODE_LEFT: return SDLK_LEFT;
        case EFI_SCAN_CODE_INSERT: return SDLK_INSERT;
        case EFI_SCAN_CODE_ESCAPE: return SDLK_ESCAPE;
        default: return 0;
    }
}

static SDL_Keycode map_key(const EFI_INPUT_KEY *k) {
    SDL_Keycode by_scan;
    SDL_Keycode by_char;

    /* The spec: a non-zero ScanCode names a special key; otherwise the
     * UnicodeChar is the printable key. Some firmwares fill both for
     * letters, so the special-key table wins when it recognizes the code. */
    by_scan = (k->ScanCode != EFI_SCAN_CODE_NULL) ? map_scan(k->ScanCode) : 0;
    if (by_scan != 0) {
        return by_scan;
    }
    by_char = (k->UnicodeChar != 0) ? map_char(k->UnicodeChar) : 0;
    return by_char;
}

/* defined below, used by the hold logic above it. */
static void queue_key(SDL_Keycode sym, Uint32 type);

/* Simulated key-up state: the set of keys currently "down", each with the
 * deadline by which it must be reported released if no further event for that
 * key arrives. Simple Text Input never reports a release, only presses and
 * auto-repeats, so this set is how the shim synthesises key-ups. */
#define SHIM_MAX_HELD 8
static SDL_Keycode        s_held[SHIM_MAX_HELD];
static unsigned long long s_held_until[SHIM_MAX_HELD];
static int                s_held_n = 0;

static int held_index(SDL_Keycode sym) {
    for (int i = 0; i < s_held_n; i++) {
        if (s_held[i] == sym) {
            return i;
        }
    }
    return -1;
}

/* Record a press or auto-repeat for a key and (re)arm its release deadline.
 * A brand-new press gets the long initial deadline (it must bridge the
 * firmware's ~500 ms gap before its first auto-repeat); a repeat of an
 * already-held key gets the short repeat deadline (repeats are dense while
 * the key is down, so the key can be dropped promptly on release). */
static void arm_hold(SDL_Keycode sym, unsigned long long now) {
    int i = held_index(sym);

    if (i < 0) {
        if (s_held_n < SHIM_MAX_HELD) {
            s_held[s_held_n] = sym;
            s_held_until[s_held_n] = now + UEFI_KEY_INITIAL_HOLD_US;
            s_held_n++;
        }
    } else {
        s_held_until[i] = now + UEFI_KEY_REPEAT_HOLD_US;
    }
}

/* Report KEYUP for every held key whose release deadline has passed. */
static void expire_holds(unsigned long long now) {
    for (int i = s_held_n - 1; i >= 0; i--) {
        if (now >= s_held_until[i]) {
            queue_key(s_held[i], SDL_KEYUP);
            s_held[i] = s_held[s_held_n - 1];
            s_held_until[i] = s_held_until[s_held_n - 1];
            s_held_n--;
        }
    }
}

static void queue_event(SDL_Event *ev) {
    if (s_queue_n < SHIM_EV_MAX) {
        s_queue[s_queue_n++] = *ev;
    }
}

static void queue_key(SDL_Keycode sym, Uint32 type) {
    SDL_Event ev;

    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.key.type = type;
    ev.key.timestamp = (Uint32) (uefi_shim_now_us() / 1000);
    ev.key.windowID = 1;
    ev.key.state = (type == SDL_KEYDOWN) ? SDL_PRESSED : SDL_RELEASED;
    ev.key.repeat = 0;
    ev.key.keysym.scancode = 0;
    ev.key.keysym.sym = sym;
    ev.key.keysym.mod = 0;
    ev.key.keysym.unused = 0;
    queue_event(&ev);
}

static void queue_quit(void) {
    SDL_Event ev;

    memset(&ev, 0, sizeof ev);
    ev.type = SDL_QUIT;
    ev.quit.type = SDL_QUIT;
    queue_event(&ev);
}

int SDL_PollEvent(SDL_Event *event) {
    unsigned long long now;

    if (event == 0) {
        return 0;
    }

    if (s_st == 0 || s_sti == 0) {
        return 0;
    }

    now = uefi_shim_now_us();

    /* 1. release any held keys whose deadline has passed (no event for that
     * key for long enough = the player let go). */
    expire_holds(now);

    /* 2. drain every keystroke the firmware currently has. ReadKeyStroke is
     * NON-blocking: it returns EFI_NOT_READY once nothing is pending, so this
     * loop always terminates. Do NOT block waiting for a key here - the game
     * polls every frame and would freeze until the next keypress. Each event
     * (a press or an auto-repeat) queues a KEYDOWN, matching SDL's repeat
     * semantics; arm_hold() keeps the key "down" and re-arms its deadline. */
    for (;;) {
        EFI_INPUT_KEY key;
        SDL_Keycode sym;

        if (s_sti->ReadKeyStroke(s_sti, &key) != EFI_SUCCESS) {
            break;   /* EFI_NOT_READY: no more keys pending. */
        }
        sym = map_key(&key);

        if (sym == SDLK_ESCAPE) {
            /* escape is the app's way out (there is no window manager to
             * close). Drop every held key so nothing stays "down". */
            for (int i = 0; i < s_held_n; i++) {
                queue_key(s_held[i], SDL_KEYUP);
            }
            s_held_n = 0;
            queue_quit();
            break;
        }

        if (sym == 0) {
            continue;   /* an unmapped key: ignore it. */
        }

        arm_hold(sym, uefi_shim_now_us());
        queue_key(sym, SDL_KEYDOWN);
    }

    /* 3. hand back one queued event, or report that there is none. */
    if (s_queue_n > 0) {
        *event = s_queue[0];
        s_queue_n--;
        memmove(&s_queue[0], &s_queue[1], s_queue_n * sizeof s_queue[0]);
        return 1;
    }
    return 0;
}

/* --- hooks installed by uefi_main.c --------------------------------------------------------- */

void uefi_shim_install(EFI_SYSTEM_TABLE *st,
                       EFI_SIMPLE_TEXT_INPUT_PROTOCOL *sti,
                       EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *err,
                       EFI_GRAPHICS_OUTPUT_PROTOCOL *gop) {
    s_st = st;
    s_sti = sti;
    s_err = err;
    s_gop = gop;
}

EFI_SYSTEM_TABLE *uefi_shim_system_table(void) {
    return s_st;
}
