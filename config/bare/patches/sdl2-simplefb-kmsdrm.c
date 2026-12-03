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
    void *map;
    size_t map_len;
    int w;             /* visible width in pixels           */
    int h;             /* visible height in pixels          */
    int pitch;         /* bytes per line (line_length)      */
    SDL_Surface *surface;  /* wraps `map`; the blit target  */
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

    fb.surface = SDL_CreateRGBSurfaceFrom(fb.map, fb.w, fb.h, 32, fb.pitch,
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

static int SimpleFB_UpdateWindowFramebuffer(_THIS, SDL_Window *window,
                                            const SDL_Rect *rects,
                                            int numrects)
{
    SDL_Surface *surface = window->surface;
    int ww, wh, i;

    (void)_this;

    if (!surface || !fb.surface) {
        return SDL_SetError("simple-framebuffer not initialized");
    }

    SDL_GetWindowSizeInPixels(window, &ww, &wh);

    if (ww <= fb.w && wh <= fb.h) {
        /* 1:1 copy, centered on the firmware framebuffer. SDL_BlitSurface
         * clips each destination rect to the fb surface. */
        const int dx = (fb.w - ww) / 2;
        const int dy = (fb.h - wh) / 2;
        if (numrects <= 0) {
            SDL_Rect full = { 0, 0, ww, wh };
            full.x += dx;
            full.y += dy;
            return SDL_BlitSurface(surface, NULL, fb.surface, &full);
        }
        for (i = 0; i < numrects; ++i) {
            SDL_Rect r = *rects++;
            r.x += dx;
            r.y += dy;
            if (SDL_BlitSurface(surface, &r, fb.surface, &r) < 0) {
                return -1;
            }
        }
        return 0;
    }

    /* The window is larger than the firmware mode (e.g. an 800x600 VBE
     * mode under BIOS): scale it down to fit, letterboxed. */
    {
        double scale = (double)fb.w / ww;
        const double sy = (double)fb.h / wh;
        SDL_Rect dst;

        if (sy < scale) {
            scale = sy;
        }
        dst.w = (int)(ww * scale);
        dst.h = (int)(wh * scale);
        if (dst.w < 1) {
            dst.w = 1;
        }
        if (dst.h < 1) {
            dst.h = 1;
        }
        dst.x = (fb.w - dst.w) / 2;
        dst.y = (fb.h - dst.h) / 2;
        return SDL_BlitScaled(surface, NULL, fb.surface, &dst);
    }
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
