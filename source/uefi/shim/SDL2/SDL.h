/*
 * SDL2/SDL.h - the SDL 2 surface the game actually uses, over UEFI.
 *
 * Placed on the include path as <SDL2/SDL.h> so the game's own
 * #include <SDL2/SDL.h> (the non-USE_SDL1 branch of sdlcompat.h) compiles
 * unmodified. The structures match the real SDL 2.32 ABI for every member
 * the game touches - including the SDL_Event union whose first member is
 * the type field, which is what the game's (SDL_KeyboardEvent*)&event cast
 * relies on.
 *
 * Everything else is deliberately absent: the firmware build defines
 * NO_AUDIO, so no audio API is declared at all.
 */
#ifndef SHIM_SDL2_SDL_H_
#define SHIM_SDL2_SDL_H_ 1

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  Uint8;
typedef uint16_t Uint16;
typedef uint32_t Uint32;
typedef uint64_t Uint64;
typedef int8_t   Sint8;
typedef int16_t  Sint16;
typedef int32_t  Sint32;
typedef int64_t  Sint64;

typedef int SDL_bool;
#define SDL_TRUE  1
#define SDL_FALSE 0

/* --- subsystems ----------------------------------------------------------- */

#define SDL_INIT_TIMER   0x00000002
#define SDL_INIT_AUDIO   0x00000010
#define SDL_INIT_VIDEO   0x00000020
#define SDL_INIT_EVENTS  0x00004000

/* --- hints ----------------------------------------------------------------- */

#define SDL_HINT_VIDEODRIVER "SDL_VIDEODRIVER"

/* --- window ---------------------------------------------------------------- */

struct SDL_Window;
typedef struct SDL_Window SDL_Window;

#define SDL_WINDOWPOS_UNDEFINED ((Sint16) 0x1FFF8000)

/* --- surface / pixels ------------------------------------------------------- */

#define SDL_SWSURFACE   0x00000000
#define SDL_DOUBLEBUF   0x00000004

typedef struct SDL_Color {
    Uint8 r, g, b, a;
} SDL_Color;

typedef struct SDL_Palette {
    int numcolors;
    SDL_Color *colors;
} SDL_Palette;

typedef struct SDL_PixelFormat {
    Uint32 format;
    SDL_Palette *palette;
    Uint8 BitsPerPixel;
    Uint8 BytesPerPixel;
    Uint8 Rmask;
    Uint8 Gmask;
    Uint8 Bmask;
    Uint8 Amask;
    Uint8 padding;
} SDL_PixelFormat;

struct SDL_Surface {
    Uint32 flags;
    SDL_PixelFormat *format;
    void *pixels;
    int w;
    int h;
    int pitch;
    void *userdata;
    struct {
        Sint16 lock_count;
        Uint32 format;
        void *reserve1;
        void *reserve2;
    } audit;
};
typedef struct SDL_Surface SDL_Surface;

typedef struct SDL_Rect {
    int x, y, w, h;
} SDL_Rect;

/* --- events ------------------------------------------------------------------ */
/* Layout-compatible with real SDL 2.32 (see the header comment at the top). */

#define SDL_QUIT                    0x100
#define SDL_WINDOWEVENT             0x200
#define SDL_WINDOWEVENT_FOCUS_GAINED 12
#define SDL_WINDOWEVENT_FOCUS_LOST   13
#define SDL_KEYDOWN                 0x300
#define SDL_KEYUP                   0x301

#define SDL_RELEASED 0
#define SDL_PRESSED  1

/* The keycodes the game maps (inputhandler.c). */
#define SDLK_ESCAPE 27
#define SDLK_RETURN 13
#define SDLK_SPACE  32
#define SDLK_TAB    9
#define SDLK_a      'a'
#define SDLK_c      'c'
#define SDLK_s      's'
#define SDLK_w      'w'
#define SDLK_x      'x'
#define SDLK_6      '6'
#define SDLK_UP     0x40000052
#define SDLK_DOWN   0x40000051
#define SDLK_LEFT   0x40000050
#define SDLK_RIGHT  0x4000004F
#define SDLK_LALT   0x400000E2
#define SDLK_RALT   0x400000E6
#define SDLK_LCTRL  0x400000E0
#define SDLK_RCTRL  0x400000E4
#define SDLK_INSERT 0x40000049

/* The 2.32 key types: a Sint32 key code and a 4-byte scancode enum, exactly
 * as the real headers define them (SDL_keycode.h / SDL_scancode.h). */
typedef Sint32 SDL_Keycode;

typedef enum SDL_Scancode {
    SDL_SCANCODE_UNKNOWN = 0,
    SDL_SCANCODE_INSERT = 73,
    SDL_SCANCODE_RIGHT = 79,
    SDL_SCANCODE_LEFT = 80,
    SDL_SCANCODE_DOWN = 81,
    SDL_SCANCODE_UP = 82,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RALT = 230
} SDL_Scancode;

#define SDL_SCANCODE_TO_KEYCODE(X) (0x40000000 | (X))

typedef struct SDL_Keysym {
    SDL_Scancode scancode;  /* 4 bytes */
    SDL_Keycode sym;        /* 4 bytes */
    Uint16 mod;
    Uint32 unused;
} SDL_Keysym;

typedef struct SDL_KeyboardEvent {
    Uint32 type;
    Uint32 timestamp;
    Uint32 windowID;
    Uint8 state;
    Uint8 repeat;
    Uint8 padding2;
    Uint8 padding3;
    SDL_Keysym keysym;
} SDL_KeyboardEvent;

typedef struct SDL_WindowEvent {
    Uint32 type;
    Uint32 timestamp;
    Uint32 windowID;
    Uint32 event;
    Sint32 data1;
    Sint32 data2;
    Uint8 padding1;
    Uint8 padding2;
    Uint16 padding3;
} SDL_WindowEvent;

typedef struct SDL_QuitEvent {
    Uint32 type;
    Uint32 reserved1;
    Sint32 reserved2;
    Uint32 reserved3;
} SDL_QuitEvent;

typedef union SDL_Event {
    Uint32 type;
    SDL_QuitEvent quit;
    SDL_WindowEvent window;
    SDL_KeyboardEvent key;
    Uint8 padding[56];
} SDL_Event;

/* --- API ---------------------------------------------------------------------- */

int  SDL_Init(Uint32 flags);
int  SDL_InitSubSystem(Uint32 flags);
void SDL_Quit(void);
void SDL_QuitSubSystem(Uint32 flags);

const char *SDL_GetError(void);
int  SDL_SetError(const char *fmt, ...);

SDL_Window *SDL_CreateWindow(const char *title, int x, int y,
                             int width, int height, Uint32 flags);
void SDL_SetWindowTitle(SDL_Window *window, const char *title);
SDL_Surface *SDL_GetWindowSurface(SDL_Window *window);

int SDL_UpdateWindowSurface(SDL_Window *window);
int SDL_UpdateWindowSurfaceRects(SDL_Window *window,
                                 const SDL_Rect *rects, int numrects);

Uint32 SDL_MapRGB(const SDL_PixelFormat *format, Uint8 r, Uint8 g, Uint8 b);
int    SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color);
int    SDL_SetPaletteColors(SDL_Palette *palette, const SDL_Color *colors,
                            int firstcolor, int ncolors);

int SDL_PollEvent(SDL_Event *event);

int           SDL_GetNumVideoDrivers(void);
const char   *SDL_GetVideoDriver(int index);
const char   *SDL_GetCurrentVideoDriver(void);
const char   *SDL_VideoDriverName(void);
int           SDL_SetHint(const char *name, const char *value);

#ifdef __cplusplus
}
#endif

#endif /* SHIM_SDL2_SDL_H_ */
