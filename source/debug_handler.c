/*
 * debug_handler.c - The game's logging levels and the memory of what was logged
 *                   last (see debug_handler.h).
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "debug_handler.h"
#include "utils/javalang.h"


/* The last messages, as a ring: `head` counts every message ever kept. */
PRIVATE char debug_handler_ring[DEBUG_HANDLER_RECENT][DEBUG_HANDLER_LINE];
PRIVATE unsigned long debug_handler_head = 0;


void debug_handler_log(const char* file, int line, const char* tag, const char* format, ...) {
    char text[512];
    va_list args;

    int used = snprintf(text, sizeof(text), "[%s:%d] %s", file, line, tag);

    if (used < 0 || used >= (int) sizeof(text)) used = 0;

    va_start(args, format);
    vsnprintf(text + used, sizeof(text) - used, format, args);
    va_end(args);

    /* The line the macros always printed. */
    fprintf(stderr, "%s\n", text);

    /* And the part of it that fits in the ring. */
    char* slot = debug_handler_ring[debug_handler_head % DEBUG_HANDLER_RECENT];

    size_t length = strlen(text);

    if (length > DEBUG_HANDLER_LINE - 1) length = DEBUG_HANDLER_LINE - 1;

    memcpy(slot, text, length);
    slot[length] = 0;
    ++debug_handler_head;
}


int debug_handler_recent_count(void) {
    return debug_handler_head < DEBUG_HANDLER_RECENT ? (int) debug_handler_head : DEBUG_HANDLER_RECENT;
}


const char* debug_handler_recent_get(int index) {
    int count = debug_handler_recent_count();

    if (index < 0 || index >= count) return "";

    return debug_handler_ring[(debug_handler_head - count + index) % DEBUG_HANDLER_RECENT];
}
