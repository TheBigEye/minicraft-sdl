/*
 * initializer.h - Startup, the window and the main loop
 *                 (Java: Game.main() and Game.run() of the original, in Minicraft
 *                 Plus minicraft.core.Initializer).
 *
 * It starts what the game is made of, makes the SDL window and then runs the
 * fixed-rate loop: sixty ticks a second for the Updater, a frame whenever there is
 * something to show for the Renderer, and the window's events (keys, focus,
 * closing) in between.
 */
#ifndef INITIALIZER_H_
#define INITIALIZER_H_ 1

#include "utils/javalang.h"

/*
 * Builds the data the game is made of: the maps' generator, the font, the
 * resources, the tiles, the menus and the recipes. Java: Tiles.initTileList() and
 * its siblings in Game.main()
 */
PUBLIC void initializer_init(void);

/*
 * Picks the video driver (compiled in with FB=1, or SDL_VIDEODRIVER) and starts SDL.
 * Returns false, after logging what to try, when there is no video. Java: nothing: the
 * JVM brings its own
 */
PUBLIC boolean initializer_init_video(void);

/*
 * Creates the window, hands its surface to the renderer and, with -DLEVELGENTEST,
 * shows the generated map in a second one. Returns false, after logging why, when
 * the window cannot be made. Java: Initializer.createAndDisplayFrame()
 */
PUBLIC boolean initializer_create_window(void);

/*
 * The main loop: ticks the game at 60 Hz, draws, reads the window's events, and
 * returns what main() should return once the game is closed. Java: Initializer.run()
 */
PUBLIC int initializer_run(void);

/* Shuts SDL down. */
PUBLIC void initializer_quit(void);

/* Frames and ticks of the last second, for the FPS counter. Java: Initializer.getCurFps() */
PUBLIC int initializer_get_fps(void);
PUBLIC int initializer_get_ticks(void);

#endif /* INITIALIZER_H_ */
