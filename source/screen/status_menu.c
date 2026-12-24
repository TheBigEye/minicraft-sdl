/*
 * status_menu.c - The HUD
 *                 (Java: the second half of Game.renderGui()).
 */
#include "status_menu.h"

#include <string.h>

#include "../entity/player.h"
#include "../extern/icons_data.h"
#include "../game.h"
#include "../gfx/color.h"
#include "../gfx/sprite_sheet.h"
#include "../item/item.h"
#include "../renderer.h"
#include "../utils/utils.h"

/* The box of the held item, in screen pixels: its two side tiles and its top. */
#define STATUS_BOX_X0 83
#define STATUS_BOX_X1 197
#define STATUS_BOX_Y  171

/* The most that fits inside it: longer than this, the name rotates. */
#define STATUS_CONTENT_WIDTH 104

/* How far down the box goes to be out of sight, and how many pixels of that a tick covers. */
#define STATUS_HIDDEN      21
#define STATUS_SLIDE_SPEED 2

/* The rotation of a long name, in pixels and in ticks (60 a second). */
#define STATUS_NAME_GAP        24
#define STATUS_TICKS_PER_PIXEL 3
#define STATUS_FIRST_WAIT      150
#define STATUS_NEXT_WAIT       180

/* Wide enough for the icon, the count and the longest item name. */
#define STATUS_STRIP_WIDTH 256

StatusMenu statusmenu;

PUBLIC void statusmenu_create(StatusMenu* this) {
    override_all(this->menu, statusmenu, tick, render);
    this->menu.init = statusmenu_init;

    screen_create(&this->strip, STATUS_STRIP_WIDTH, 8, &icons_spritesheet);
    statusmenu_init(&this->menu);
}


PUBLIC void statusmenu_init(Menu* this) {
    StatusMenu* status = (StatusMenu*) this;

    status->name[0] = '\0';
    status->nameX = 8;
    status->slide = STATUS_HIDDEN;
    status->scrollTicks = 0;
    status->holding = false;
}


PUBLIC OVERRIDE void statusmenu_tick(Menu* this) {
    StatusMenu* status = (StatusMenu*) this;

    if (!game_isInGame) {
        statusmenu_init(this);
        return;
    }

    Item* item = game_player->activeItem;

    if (!item) {
        /* The strip keeps its picture, so the box has something to slide away with. */
        status->slide = math_min(status->slide + STATUS_SLIDE_SPEED, STATUS_HIDDEN);
        status->holding = false;
        return;
    }

    /* Drawn again every tick, because the count changes. */
    status->strip.clear(&status->strip, 255);
    item_render_inventory(item, &status->strip, 0, 0);
    status->nameX = item->id == ITEM_RESOURCE ? 32 : 8;

    char name[sizeof(status->name)] = {0};
    item_get_name(item, name, sizeof(name));

    if (!status->holding || strcmp(name, status->name) != 0) {
        string_copy(status->name, name);
        status->scrollTicks = 0;
        status->holding = true;

    } else if (status->slide == 0) {
        ++status->scrollTicks;
    }

    status->slide = math_max(status->slide - STATUS_SLIDE_SPEED, 0);
}


/* How far a name too long for the box has rotated, in pixels. */
PRIVATE int statusmenu_name_offset(const StatusMenu* this, int period) {
    int ticks = this->scrollTicks - STATUS_FIRST_WAIT;

    if (ticks < 0) return 0;

    int turn = period * STATUS_TICKS_PER_PIXEL;
    int phase = ticks % (turn + STATUS_NEXT_WAIT);

    return phase < turn ? phase / STATUS_TICKS_PER_PIXEL : 0;
}


/* The box in the middle of the bar, with the icon, the count and the name. */
PRIVATE void statusmenu_render_box(const StatusMenu* this, Screen* screen) {
    if (this->slide >= STATUS_HIDDEN) return;

    int frame = color_get4(-1, 1, 5, 445);
    int fill = color_get4(5, 5, 5, 5);
    int top = STATUS_BOX_Y + this->slide;
    int bottom = top + 13;
    int middle = top + 5;

    /* The frame of the inventory, placed by pixel: font_render_frame() only knows whole tiles. */
    for (int x = STATUS_BOX_X0 + 8; x < STATUS_BOX_X1; x += 8) {
        int xx = math_min(x, STATUS_BOX_X1 - 8);

        screen->render(screen, xx, middle, SPRITE(4, 3), fill, 0);
        screen->render(screen, xx, top, SPRITE(3, 3), frame, 0);
        screen->render(screen, xx, bottom, SPRITE(3, 3), frame, 2);
    }

    screen->render(screen, STATUS_BOX_X0, middle, SPRITE(4, 3), frame, 0);
    screen->render(screen, STATUS_BOX_X1, middle, SPRITE(4, 3), frame, 1);
    screen->render(screen, STATUS_BOX_X0, top, SPRITE(2, 3), frame, 0);
    screen->render(screen, STATUS_BOX_X1, top, SPRITE(2, 3), frame, 1);
    screen->render(screen, STATUS_BOX_X0, bottom, SPRITE(2, 3), frame, 2);
    screen->render(screen, STATUS_BOX_X1, bottom, SPRITE(2, 3), frame, 3);

    /* Icon, count and name are centred together. Icon and count stay put; only the name moves. */
    int nameX = this->nameX;
    int length = math_min((int) strlen(this->name) * 8, this->strip.w - nameX);
    int width = math_min(nameX + length, STATUS_CONTENT_WIDTH);
    int period = length + STATUS_NAME_GAP;
    int offset = nameX + length > width ? statusmenu_name_offset(this, period) : 0;

    int textX = (WIDTH - width) / 2;
    int textY = top + 7;

    for (int y = 0; y < 8 && textY + y < screen->h; ++y) {
        const byte* from = this->strip.pixels + y * this->strip.w;
        byte* to = screen->pixels + (textY + y) * screen->w + textX;

        for (int x = 0; x < width; ++x) {
            int source = x;

            if (x >= nameX) {
                int column = (x - nameX + offset) % period;

                if (column >= length) continue;
                source = nameX + column;
            }

            if (from[source] != 255) to[x] = from[source];
        }
    }
}


PUBLIC OVERRIDE void statusmenu_render(Menu* this, Screen* screen) {
    if (!game_isInGame) return;

    /* The bar: the frame of the inventory, of which only the top edge is on screen. */
    for (int x = 0; x < screen->w; x += 8) {
        screen->render(screen, x, screen->h - 16, SPRITE(4, 3), color_get4(5, 5, 5, 5), 0);
        screen->render(screen, x, screen->h - 8, SPRITE(4, 3), color_get4(5, 5, 5, 5), 0);
        screen->render(screen, x, screen->h - 20, SPRITE(3, 3), color_get4(-1, 1, 5, 445), 0);
    }

    /* The HUD: health on top, stamina below it. */
    for (int i = 0; i < 10; ++i) {
        if (i < game_player->mob.health) {
            screen->render(screen, 2 + i * 8, screen->h - 16, SPRITE(0, 3), color_get4(-1, 200, 500, 533), 0);
        } else {
            screen->render(screen, 2 + i * 8, screen->h - 16, SPRITE(0, 3), color_get4(-1, 100, 000, 000), 0);
        }

        if (game_player->staminaRechargeDelay > 0) {
            if (game_player->staminaRechargeDelay / 4 % 2 == 0) {
                screen->render(screen, 2 + i * 8, screen->h - 8, SPRITE(1, 3), color_get4(-1, 555, 000, 000), 0);
            } else {
                screen->render(screen, 2 + i * 8, screen->h - 8, SPRITE(1, 3), color_get4(-1, 110, 000, 000), 0);
            }
        } else {
            if (i < game_player->stamina) {
                screen->render(screen, 2 + i * 8, screen->h - 8, SPRITE(1, 3), color_get4(-1, 220, 550, 553), 0);
            } else {
                screen->render(screen, 2 + i * 8, screen->h - 8, SPRITE(1, 3), color_get4(-1, 110, 000, 000), 0);
            }
        }
    }

    statusmenu_render_box((const StatusMenu*) this, screen);
}


PUBLIC void statusmenu_free(StatusMenu* this) {
    screen_free(&this->strip);
}
