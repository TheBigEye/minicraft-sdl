/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  [minicraft-bare]
  This file REPLACES the upstream src/video/kmsdrm/SDL_kmsdrmvideo.c in the
  SDL2 source tree that the Minicraft ISO build (config/bare/build.py)
  compiles. config/bare/build.py deletes the other upstream KMSDRM sources
  (the EGL/libdrm/gbm/udev machinery) and copies this file in their place;
  it also patches the generated `configure` so that
  SDL_VIDEO_DRIVER_KMSDRM is defined unconditionally for this build.

  The ISO boots a minimal kernel (config/bare/kernel.sh) that exposes the
  firmware framebuffer (OVMF GOP on the UEFI path, a VBE mode on the BIOS
  path) through sysfb + simplefb as /dev/fb0 (the 6.1 fbdev stack; in 6.3+
  this moved to DRM as simpledrm), and PS/2 or USB keyboards through evdev
  (/dev/input/event*). That is all there is: no EGL stack, no libdrm, no
  gbm, no udev, and no KMS mode-setting.

  The upstream KMSDRM driver cannot work in that environment: it requires
  an EGL context for every window (which forces OpenGL windows - the game
  renders with SDL_GetWindowSurface() software pixel writes, so it would
  not work even with EGL) and it needs a real KMS master.

  So this driver keeps the name "KMSDRM" (the initramfs init sets
  SDL_VIDEODRIVER=KMSDRM and the game sets the same hint - neither may
  change) but implements it as a simple-framebuffer video driver:

    * the window surface is an ordinary CPU XRGB8888 surface;
    * on each UpdateWindowFramebuffer it is copied into the mmapped
      /dev/fb0 (centered; scaled to fit when the window is larger than the
      firmware's mode - some BIOSes only offer 800x600);
    * keyboard (and mouse) input comes from SDL's own evdev pump, the same
      one the dummy driver uses for its "evdev" variant.

  The driver is compiled under #ifdef SDL_VIDEO_DRIVER_KMSDRM exactly like
  the upstream one, and is only enabled by the ISO's patched configure.
*/
#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_KMSDRM

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <linux/fb.h>

#include "SDL_video.h"
#include "SDL_hints.h"
#include "../SDL_sysvideo.h"

#define SIMPLEFB_FB_DEVICE "/dev/fb0"

#ifdef SDL_INPUT_LINUXEV
/* SDL's evdev input layer (the same one the dummy driver's "evdev"
 * variant uses for its keyboard/mouse pump). */
#include "../../core/linux/SDL_evdev.h"
#endif

/* The firmware framebuffer, mmapped once in VideoInit. */
struct SimpleFB_Fb
{
    int fd;
    void *map;          /* the real framebuffer (mmap of /dev/fb0)         */
    size_t map_len;
    int w;              /* visible width in pixels                         */
    int h;              /* visible height in pixels                        */
    int pitch;          /* bytes per line (line_length)                    */
    void *backbuf;      /* double buffer: draw here, then push to `map`    */
    SDL_Surface *surface;  /* wraps `backbuf`; the blit target             */
    int rot;            /* 0 = standard XRGB8888 (as-is); 1 = QEMU 10.0.13 */
                        /* LFB channel swap (bytes written as R,B,G,0)     */
};

static struct SimpleFB_Fb fb;

/* Initialization/Query functions */
static int SimpleFB_VideoInit(_THIS);
static void SimpleFB_VideoQuit(_THIS);
static void SimpleFB_PumpEvents(_THIS);
static int SimpleFB_CreateWindowFramebuffer(_THIS, SDL_Window *window,
                                            Uint32 *format, void **pixels,
                                            int *pitch);
static int SimpleFB_UpdateWindowFramebuffer(_THIS, SDL_Window *window,
                                            const SDL_Rect *rects,
                                            int numrects);
static void SimpleFB_DestroyWindowFramebuffer(_THIS, SDL_Window *window);

static void SimpleFB_DeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static int SimpleFB_Available(void)
{
    /* Only advertise ourselves when a framebuffer is actually there, so a
     * bare SDL_VideoInit() on a host without /dev/fb0 never picks this
     * driver by accident. */
    return access(SIMPLEFB_FB_DEVICE, R_OK | W_OK) == 0;
}

static SDL_VideoDevice *SimpleFB_CreateDevice(void)
{
    SDL_VideoDevice *device;

    if (!SimpleFB_Available()) {
        return NULL;
    }

    device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(SDL_VideoDevice));
    if (!device) {
        SDL_OutOfMemory();
        return NULL;
    }

    /* No GPU of any kind: keep the generic code off the "window surface
     * backed by a GL texture" path in SDL_CreateWindowFramebuffer(). */
    device->is_dummy = SDL_TRUE;

    device->VideoInit = SimpleFB_VideoInit;
    device->VideoQuit = SimpleFB_VideoQuit;
    device->PumpEvents = SimpleFB_PumpEvents;
    device->CreateWindowFramebuffer = SimpleFB_CreateWindowFramebuffer;
    device->UpdateWindowFramebuffer = SimpleFB_UpdateWindowFramebuffer;
    device->DestroyWindowFramebuffer = SimpleFB_DestroyWindowFramebuffer;
    device->free = SimpleFB_DeleteDevice;

    return device;
}

VideoBootStrap KMSDRM_bootstrap = {
    "KMSDRM", "SDL simple-framebuffer video driver (KMSDRM name)",
    SimpleFB_CreateDevice,
    NULL /* no ShowMessageBox implementation */
};

static void SimpleFB_PumpEvents(_THIS)
{
#ifdef SDL_INPUT_LINUXEV
    (void)_this;
    SDL_EVDEV_Poll();
#else
    (void)_this;
#endif
}

static int SimpleFB_VideoInit(_THIS)
{
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    SDL_DisplayMode mode;
    int ok = 0;

    fb.fd = open(SIMPLEFB_FB_DEVICE, O_RDWR);
    if (fb.fd < 0) {
        SDL_SetError("could not open %s: %s",
                     SIMPLEFB_FB_DEVICE, strerror(errno));
        return -1;
    }
    if (ioctl(fb.fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        SDL_SetError("FBIOGET_VSCREENINFO failed: %s", strerror(errno));
        goto done;
    }
    if (ioctl(fb.fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        SDL_SetError("FBIOGET_FSCREENINFO failed: %s", strerror(errno));
        goto done;
    }

    if (vinfo.bits_per_pixel != 32) {
        SDL_SetError("%s is %u bits per pixel, but this driver only "
                     "supports 32-bit (XRGB8888) framebuffers",
                     SIMPLEFB_FB_DEVICE, vinfo.bits_per_pixel);
        goto done;
    }
    if (finfo.smem_len <= 0 || finfo.line_length % 4 != 0) {
        SDL_SetError("%s has an unusable memory layout (smem_len=%lu, "
                     "line_length=%u)", SIMPLEFB_FB_DEVICE,
                     (unsigned long)finfo.smem_len, finfo.line_length);
        goto done;
    }

    fb.map = mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE,
                  MAP_SHARED, fb.fd, 0);
    if (fb.map == MAP_FAILED) {
        SDL_SetError("could not mmap %s: %s",
                     SIMPLEFB_FB_DEVICE, strerror(errno));
        goto done;
    }
    fb.map_len = finfo.smem_len;
    fb.w = (int)vinfo.xres;
    fb.h = (int)vinfo.yres;
    fb.pitch = (int)finfo.line_length;

    /* Channel-order mode. QEMU's std-VGA 32-bit LFB byte order differs
     * between builds/versions: most recent QEMU expose a standard
     * little-endian XRGB8888 LFB (write the pixel as-is), while the
     * 10.0.13 build used to ship with this ISO had a one-step channel
     * rotation quirk. Default to the standard order; set
     * SIMPLEFB_ROTATION=1 to restore the QEMU-10.0.13 R,B,G,0 write. */
    {
        const char *r = getenv("SIMPLEFB_ROTATION");
        fb.rot = (r && (r[0] == '1' || r[0] == 'q')) ? 1 : 0;
    }

    /* Double buffer: the scaled frame is drawn into a private RAM buffer,
     * then pushed to the real framebuffer in one shot at the vblank (see
     * SimpleFB_UpdateWindowFramebuffer). Drawing straight into the memory the
     * display is scanning out is what caused the visible black sweep. */
    fb.backbuf = SDL_malloc((size_t) fb.h * (size_t) fb.pitch);
    if (!fb.backbuf) {
        SDL_OutOfMemory();
        goto done;
    }

    /* The blit target is the back buffer (NOT the live framebuffer). The
     * per-pixel channel rotation (mode 1 only) is applied inside
     * SimpleFB_Present; the surface stays a plain XRGB8888. */
    fb.surface = SDL_CreateRGBSurfaceFrom(fb.backbuf, fb.w, fb.h, 32, fb.pitch,
                                          0x00FF0000, 0x0000FF00,
                                          0x000000FF, 0);
    if (!fb.surface) {
        goto done;
    }

    SDL_zero(mode);
    mode.format = SDL_PIXELFORMAT_XRGB8888;
    mode.w = fb.w;
    mode.h = fb.h;
    mode.refresh_rate = 60;
    mode.driverdata = NULL;
    if (SDL_AddBasicVideoDisplay(&mode) < 0) {
        goto done;
    }
    SDL_AddDisplayMode(&_this->displays[0], &mode);

#ifdef SDL_INPUT_LINUXEV
    if (SDL_EVDEV_Init() < 0) {
        /* Keyboard is what makes the game playable, so treat it as fatal. */
        goto done;
    }
#endif

    ok = 1;

done:
    if (!ok) {
        if (fb.surface) {
            SDL_FreeSurface(fb.surface);
            fb.surface = NULL;
        }
        if (fb.backbuf) {
            SDL_free(fb.backbuf);
            fb.backbuf = NULL;
        }
        if (fb.map) {
            munmap(fb.map, fb.map_len);
            fb.map = NULL;
        }
        close(fb.fd);
        fb.fd = -1;
        return -1;
    }
    return 0;
}

static void SimpleFB_VideoQuit(_THIS)
{
    (void)_this;
#ifdef SDL_INPUT_LINUXEV
    SDL_EVDEV_Quit();
#endif
    if (fb.surface) {
        SDL_FreeSurface(fb.surface);
        fb.surface = NULL;
    }
    if (fb.backbuf) {
        SDL_free(fb.backbuf);
        fb.backbuf = NULL;
    }
    if (fb.map) {
        munmap(fb.map, fb.map_len);
        fb.map = NULL;
    }
    if (fb.fd >= 0) {
        close(fb.fd);
        fb.fd = -1;
    }
}

static int SimpleFB_CreateWindowFramebuffer(_THIS, SDL_Window *window,
                                            Uint32 *format, void **pixels,
                                            int *pitch)
{
    void *buffer;
    int w, h;

    (void)_this;

    SDL_GetWindowSizeInPixels(window, &w, &h);

    /* Allocate only the pixel buffer. The generic layer wraps it in an
     * SDL_Surface (window->surface, SDL_DONTFREE) which is the sole owner
     * and frees it with a plain SDL_free() when the window goes away, so
     * SDL_malloc() here keeps the allocation and the free paired. */
    buffer = SDL_malloc(w * 4 * h);
    if (!buffer) {
        SDL_OutOfMemory();
        return -1;
    }

    *format = SDL_PIXELFORMAT_XRGB8888;
    *pixels = buffer;
    *pitch = w * 4;
    return 0;
}

/*
 * Present the game's XRGB8888 window on the display. Two things happen in a
 * single per-pixel pass:
 *
 *  1) The window is scaled to FIT the framebuffer -- letterboxed and
 *     centered, aspect ratio preserved (no stretching) -- with
 *     NEAREST-neighbour sampling. The game renders a 288x192 world at 3x
 *     (an 864x576 window); scaling to fit (not a 1:1 copy) makes it fill
 *     the screen, and nearest-neighbour keeps those chunky pixels crisp
 *     (a bilinear scale would smear the sprites).
 *
 *  2) Optional per-pixel channel rotation (fb.rot == 1 only). Some QEMU
 *     std-VGA LFB builds (notably the 10.0.13 this ISO was first verified
 *     on) display a pixel's bytes (b0,b1,b2,b3) as RGB (b0,b2,b1) -- a
 *     one-step channel rotation (confirmed with a 12-colour grid) -- so an
 *     XRGB8888 pixel 0x00RRGGBB must be written as R | (B<<8) | (G<<16)
 *     (LFB bytes R,B,G,0). Modern/standard QEMU expose a plain little-endian
 *     XRGB8888 LFB, so fb.rot is 0 and the pixel is written as-is. The mode
 *     is selected by the SIMPLEFB_ROTATION environment variable.
 */
static void SimpleFB_Present(const SDL_Surface *src, SDL_Surface *dst) {
    int sw = src->w, sh = src->h;
    int dw, dh, dx, dy, x, y;
    double scale;

    /* Fit the source into the framebuffer, preserving its aspect ratio. */
    scale = (double) dst->w / (double) sw;
    {
        const double sy = (double) dst->h / (double) sh;
        if (sy < scale) {
            scale = sy;
        }
    }
    dw = (int) (sw * scale + 0.5);
    dh = (int) (sh * scale + 0.5);
    if (dw < 1) {
        dw = 1;
    }
    if (dh < 1) {
        dh = 1;
    }
    dx = (dst->w - dw) / 2;
    dy = (dst->h - dh) / 2;

    /* Clear the whole frame first: the game only covers the dw x dh region,
     * so the letterbox margins keep whatever was on the framebuffer (e.g.
     * the kernel's boot console text). Blacking the frame each presentation
     * keeps the margins clean. */
    memset(dst->pixels, 0, (size_t) dst->h * dst->pitch);

    for (y = 0; y < dh; ++y) {
        const Uint32 *srow = (const Uint32 *)
            ((const Uint8 *) src->pixels + (size_t) (y * sh / dh) * src->pitch);
        Uint32 *drow = (Uint32 *)
            ((Uint8 *) dst->pixels + (size_t) (dy + y) * dst->pitch) + dx;
        for (x = 0; x < dw; ++x) {
            Uint32 v = srow[x * sw / dw];
            if (fb.rot == 1) {
                v = ((v >> 16) & 0xffu) | ((v & 0xffu) << 8)
                  | (((v >> 8) & 0xffu) << 16);
            }
            drow[x] = v;
        }
    }
}

static int SimpleFB_UpdateWindowFramebuffer(_THIS, SDL_Window *window,
                                            const SDL_Rect *rects,
                                            int numrects)
{
    SDL_Surface *surface = window->surface;

    (void) _this;
    (void) rects;      /* the whole window is re-presented each frame */
    (void) numrects;

    if (!surface || !fb.surface || !fb.map) {
        return SDL_SetError("simple-framebuffer not initialized");
    }

    /* Render the frame into the back buffer (not the live framebuffer). */
    SimpleFB_Present(surface, fb.surface);

    /* Push it to the real framebuffer in one shot, timed to the vertical
     * retrace. FBIO_WAITFORVSYNC is best-effort (some fbdevs don't implement
     * it); even when it fails the single fast memcpy is far less likely to
     * tear than drawing directly into the memory being scanned out. */
    {
        struct fb_var_screeninfo vsync;

        memset(&vsync, 0, sizeof vsync);
        (void) ioctl(fb.fd, FBIO_WAITFORVSYNC, &vsync);
        memcpy(fb.map, fb.backbuf, (size_t) fb.h * (size_t) fb.pitch);
    }
    return 0;
}

static void SimpleFB_DestroyWindowFramebuffer(_THIS, SDL_Window *window)
{
    (void)_this;
    (void)window;

    /* The window surface (and its pixel buffer) is owned by the generic
     * layer, which frees it in SDL_DestroyWindowSurface; there is
     * nothing driver-side to release. */
}

#endif /* SDL_VIDEO_DRIVER_KMSDRM */

/* vi: set ts=4 sw=4 expandtab: */
