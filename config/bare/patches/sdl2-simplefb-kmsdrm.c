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
  2. Altered source versions must be plainly marked as such, and must not
     be misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  [minicraft-bare]
  This file REPLACES the upstream src/video/kmsdrm/SDL_kmsdrmvideo.c in the
  SDL2 source tree that the Minicraft ISO build (config/bare/build.py)
  compiles. config/bare/build.py deletes the other upstream KMSDRM sources
  (the EGL/libdrm/gbm/udev machinery) and copies this file in their place;
  it also patches the generated `configure` so that
  SDL_VIDEO_DRIVER_KMSDRM is defined unconditionally for this build.

  The ISO boots a minimal Linux kernel (config/bare/kernel.sh) on BIOS or
  UEFI (i686 or x86_64) that exposes a linear framebuffer as /dev/fb0
  (via DRM fbdev emulation on simpledrm/bochs/virtio/vbox/vmwgfx, or
  vesafb/efifb fallback) and PS/2 or USB keyboards through evdev
  (/dev/input/event*). There is no EGL stack, no libdrm, no gbm, no udev,
  and no KMS mode-setting needed in userspace.

  The upstream KMSDRM driver cannot work in that environment: it requires
  an EGL context for every window (which forces OpenGL windows - the game
  renders with SDL_GetWindowSurface() software pixel writes, so it would
  not work even with EGL) and it needs a real KMS master.

  So this driver keeps the name "KMSDRM" (the initramfs init sets
  SDL_VIDEODRIVER=KMSDRM and the game sets the same hint - neither may
  change) but implements it as a Linux framebuffer (/dev/fb0) video driver:

    * the window surface is an ordinary CPU XRGB8888 surface;
    * on each UpdateWindowFramebuffer it is scaled (nearest-neighbour,
      aspect ratio preserved, centered) into a RAM back buffer and copied
      to the mmapped /dev/fb0 (supporting 32-bit, 24-bit and 16-bit modes);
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

/* The Linux framebuffer, mmapped once in VideoInit. */
struct SimpleFB_Fb
{
    int fd;
    void *map;          /* the real framebuffer (mmap of /dev/fb0)         */
    size_t map_len;
    int w;              /* visible width in pixels                         */
    int h;              /* visible height in pixels                        */
    int pitch;          /* bytes per line (line_length)                    */
    int bpp;            /* bits per pixel (32, 24 or 16)                   */
    Uint32 r_off;       /* channel bit offsets from fb_var_screeninfo      */
    Uint32 g_off;
    Uint32 b_off;
    Uint32 r_len;       /* channel bit lengths                             */
    Uint32 g_len;
    Uint32 b_len;
    void *backbuf;      /* double buffer: draw here, then push to `map`    */
    int rot;            /* 0 = fb_var_screeninfo order; 1 = QEMU 10.0.13   */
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
    "KMSDRM", "SDL Linux framebuffer video driver (KMSDRM name)",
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

    if (vinfo.bits_per_pixel != 32 && vinfo.bits_per_pixel != 24
        && vinfo.bits_per_pixel != 16) {
        SDL_SetError("%s is %u bits per pixel (need 32, 24 or 16)",
                     SIMPLEFB_FB_DEVICE, vinfo.bits_per_pixel);
        goto done;
    }
    if (finfo.smem_len <= 0 || finfo.line_length == 0) {
        SDL_SetError("%s has an unusable memory layout (smem_len=%lu, "
                     "line_length=%u)", SIMPLEFB_FB_DEVICE,
                     (unsigned long)finfo.smem_len, finfo.line_length);
        goto done;
    }

    fb.map = mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE,
                  MAP_SHARED, fb.fd, 0);
    if (fb.map == MAP_FAILED) {
        fb.map = NULL;
        SDL_SetError("could not mmap %s: %s",
                     SIMPLEFB_FB_DEVICE, strerror(errno));
        goto done;
    }
    fb.map_len = finfo.smem_len;
    fb.w = (int)vinfo.xres;
    fb.h = (int)vinfo.yres;
    fb.pitch = (int)finfo.line_length;
    fb.bpp = (int)vinfo.bits_per_pixel;
    fb.r_off = vinfo.red.offset;
    fb.g_off = vinfo.green.offset;
    fb.b_off = vinfo.blue.offset;
    fb.r_len = vinfo.red.length ? vinfo.red.length : 8;
    fb.g_len = vinfo.green.length ? vinfo.green.length : 8;
    fb.b_len = vinfo.blue.length ? vinfo.blue.length : 8;

    /* Channel-order mode. QEMU's std-VGA 32-bit LFB byte order differs
     * between builds/versions: standard QEMU exposes little-endian XRGB8888,
     * while the 10.0.13 build used to first verify this ISO had a one-step
     * channel rotation quirk. Default to the standard order; set
     * SIMPLEFB_ROTATION=1 to restore the QEMU-10.0.13 R,B,G,0 write. */
    {
        const char *r = getenv("SIMPLEFB_ROTATION");
        fb.rot = (r && (r[0] == '1' || r[0] == 'q')) ? 1 : 0;
    }

    /* Double buffer: the scaled frame is drawn into a private RAM buffer,
     * then pushed to the real framebuffer in one shot at the vblank (see
     * SimpleFB_UpdateWindowFramebuffer). Drawing straight into the memory the
     * display is scanning out causes visible tearing/sweep artifacts. */
    fb.backbuf = SDL_malloc((size_t)fb.h * (size_t)fb.pitch);
    if (!fb.backbuf) {
        SDL_OutOfMemory();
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
    if (fb.map && fb.backbuf) {
        memset(fb.map, 0, (size_t)fb.h * (size_t)fb.pitch);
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
    buffer = SDL_malloc((size_t)w * 4u * (size_t)h);
    if (!buffer) {
        SDL_OutOfMemory();
        return -1;
    }

    *format = SDL_PIXELFORMAT_XRGB8888;
    *pixels = buffer;
    *pitch = w * 4;
    return 0;
}

static Uint32 SimpleFB_PackPixel(Uint32 xrgb)
{
    Uint32 r = (xrgb >> 16) & 0xffu;
    Uint32 g = (xrgb >> 8) & 0xffu;
    Uint32 b = xrgb & 0xffu;

    if (fb.bpp == 32 && fb.rot == 1) {
        return r | (b << 8) | (g << 16);
    }
    if (fb.bpp == 32 && fb.r_off == 16 && fb.g_off == 8 && fb.b_off == 0) {
        return xrgb;
    }
    return ((r >> (8u - fb.r_len)) << fb.r_off)
         | ((g >> (8u - fb.g_len)) << fb.g_off)
         | ((b >> (8u - fb.b_len)) << fb.b_off);
}

/*
 * Present the game's XRGB8888 window on the display.
 *
 * The window is scaled to FIT the framebuffer -- letterboxed and centered,
 * aspect ratio preserved (no stretching) -- with NEAREST-neighbour sampling
 * so the chunky pixel art stays crisp. Supports 32bpp (fast path for
 * standard XRGB8888), 24bpp and 16bpp framebuffers.
 */
static void SimpleFB_Present(const SDL_Surface *src)
{
    int sw = src->w, sh = src->h;
    int dw, dh, dx, dy, x, y;
    double scale;
    const int fast_xrgb = (fb.bpp == 32 && fb.rot == 0
                           && fb.r_off == 16 && fb.g_off == 8 && fb.b_off == 0);

    scale = (double)fb.w / (double)sw;
    {
        const double sy = (double)fb.h / (double)sh;
        if (sy < scale) {
            scale = sy;
        }
    }
    dw = (int)(sw * scale + 0.5);
    dh = (int)(sh * scale + 0.5);
    if (dw < 1) {
        dw = 1;
    }
    if (dh < 1) {
        dh = 1;
    }
    dx = (fb.w - dw) / 2;
    dy = (fb.h - dh) / 2;

    /* Clear margins (covers boot console text on letterbox borders). */
    memset(fb.backbuf, 0, (size_t)fb.h * (size_t)fb.pitch);

    if (fb.bpp == 32) {
        for (y = 0; y < dh; ++y) {
            const Uint32 *srow = (const Uint32 *)
                ((const Uint8 *)src->pixels + (size_t)(y * sh / dh) * (size_t)src->pitch);
            Uint32 *drow = (Uint32 *)
                ((Uint8 *)fb.backbuf + (size_t)(dy + y) * (size_t)fb.pitch) + dx;
            if (fast_xrgb) {
                for (x = 0; x < dw; ++x) {
                    drow[x] = srow[x * sw / dw];
                }
            } else {
                for (x = 0; x < dw; ++x) {
                    drow[x] = SimpleFB_PackPixel(srow[x * sw / dw]);
                }
            }
        }
    } else if (fb.bpp == 24) {
        for (y = 0; y < dh; ++y) {
            const Uint32 *srow = (const Uint32 *)
                ((const Uint8 *)src->pixels + (size_t)(y * sh / dh) * (size_t)src->pitch);
            Uint8 *drow = (Uint8 *)fb.backbuf
                + (size_t)(dy + y) * (size_t)fb.pitch + (size_t)dx * 3u;
            for (x = 0; x < dw; ++x) {
                Uint32 p = SimpleFB_PackPixel(srow[x * sw / dw]);
                drow[x * 3 + 0] = (Uint8)(p & 0xffu);
                drow[x * 3 + 1] = (Uint8)((p >> 8) & 0xffu);
                drow[x * 3 + 2] = (Uint8)((p >> 16) & 0xffu);
            }
        }
    } else if (fb.bpp == 16) {
        for (y = 0; y < dh; ++y) {
            const Uint32 *srow = (const Uint32 *)
                ((const Uint8 *)src->pixels + (size_t)(y * sh / dh) * (size_t)src->pitch);
            Uint16 *drow = (Uint16 *)
                ((Uint8 *)fb.backbuf + (size_t)(dy + y) * (size_t)fb.pitch) + dx;
            for (x = 0; x < dw; ++x) {
                drow[x] = (Uint16)SimpleFB_PackPixel(srow[x * sw / dw]);
            }
        }
    }
}

static int SimpleFB_UpdateWindowFramebuffer(_THIS, SDL_Window *window,
                                            const SDL_Rect *rects,
                                            int numrects)
{
    SDL_Surface *surface = window->surface;

    (void)_this;
    (void)rects;
    (void)numrects;

    if (!surface || !fb.backbuf || !fb.map) {
        return SDL_SetError("simple-framebuffer not initialized");
    }

    SimpleFB_Present(surface);

    {
        struct fb_var_screeninfo vsync;

        memset(&vsync, 0, sizeof vsync);
        (void)ioctl(fb.fd, FBIO_WAITFORVSYNC, &vsync);
        memcpy(fb.map, fb.backbuf, (size_t)fb.h * (size_t)fb.pitch);
    }
    return 0;
}

static void SimpleFB_DestroyWindowFramebuffer(_THIS, SDL_Window *window)
{
    (void)_this;
    (void)window;
}

#endif /* SDL_VIDEO_DRIVER_KMSDRM */

/* vi: set ts=4 sw=4 expandtab: */
