/*
 * renderer.h - Drawing a frame and putting it on the window
 *              (Java: Game.render(), renderGui() and renderFocusNagger() of the
 *              original, in Minicraft Plus minicraft.core.Renderer).
 *
 * It draws the world (the flat view, or the first-person one), the light overlay
 * of the caves and of the night, the HUD, the menu and the focus prompt into the
 * 288x192 palette screen, and then copies that screen onto the window's surface,
 * changing only the pixels that are not what they were.
 */
#ifndef RENDERER_H_
#define RENDERER_H_ 1

#include "utils/javalang.h"

#include "gfx/screen.h"
#include "sdl_compat.h"

#define HEIGHT 192  /* Internal screen height in pixels. Java: `HEIGHT` */
#define WIDTH 288   /* Internal screen width in pixels. Java: `WIDTH` */
#if defined(__DJGPP__) && defined(USE_SDL3)
#define SCALE 2     /* Fit the DOS software surface inside 640x480 VBE. */
#else
#define SCALE 3     /* Window scale factor per internal pixel. Java: `SCALE` */
#endif

/* Also reachable with -DDOS_VIEWPORT, to try the letterboxing on a desktop. */
#if defined(__DJGPP__) && defined(USE_SDL3) && !defined(DOS_VIEWPORT)
#define DOS_VIEWPORT 1
#endif

/* Main framebuffer the world and the HUD draw into. Java: `public static Screen screen` */
extern Screen renderer_screen;

/* Light map overlaid on the caves, and above ground at night. Java: `private static Screen lightScreen` */
extern Screen renderer_lightScreen;

/* In SDL1 the "window" is the video surface itself. */
#ifdef USE_SDL1
typedef SDL_Surface RendererWindow;
#else
typedef SDL_Window RendererWindow;
#endif

/*
 * Builds the 6x6x6 colour cube, the two screens and the memory the blit remembers
 * the last picture in. Returns false, after logging why, when there is not enough
 * of it. Java: Renderer.initScreen()
 */
PUBLIC boolean renderer_init_screen(void);

/*
 * Gives the renderer the window it draws on and its surface, which the Initializer
 * has just made: the C counterpart of adding the Canvas to the JFrame.
 */
PUBLIC void renderer_attach_canvas(RendererWindow* window, SDL_Surface* surface);

/* Repaints the whole window on the next frame: it was exposed, or its surface was lost. */
PUBLIC void renderer_request_refresh(void);

/* Whether a repaint of the whole window is waiting for the next frame. */
PUBLIC boolean renderer_needs_refresh(void);

/*
 * Draws one frame and presents it. Returns 1 when it did, 0 when the window's
 * surface is not there yet (try again next pass: that is not an error) and -1 when
 * the window cannot be drawn to for good. Java: Renderer.render()
 */
PUBLIC int renderer_render(void);

/* Releases the screens and what the blit remembers. */
PUBLIC void renderer_free(void);

#endif /* RENDERER_H_ */
