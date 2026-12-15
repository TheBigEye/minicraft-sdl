/*
 * javalang.h - A vocabulary layer that lets this C port read like Java.
 *
 * Minicraft's Java source uses `public`, `private`, `static`, `final`,
 * `boolean`, `true`, `false`, `null`, `this` and `new`. C has no equivalent
 * for most of them, so this header supplies what can be supplied and states
 * plainly what cannot.
 *
 * ACCESS MODIFIERS
 *
 *   PUBLIC    Expands to nothing. Marks a declaration that belongs to the
 *             class API, i.e. one that appears in the header.
 *
 *   PRIVATE   Compiles to `static`. Use it at FILE SCOPE, in front of the
 *             helpers a class keeps to itself. Never use it inside a struct:
 *             `static` is illegal there, so the compiler catches the slip.
 *
 *   STATIC    Compiles to `static`. Use it at file scope for the members
 *             Java would call static, meaning shared by every instance
 *             rather than per object.
 *
 *   FINAL     Compiles to `const`.
 *
 *   OVERRIDE  Expands to nothing. Java's @Override: put it in front of a
 *             function that replaces a method of the base class, i.e. one
 *             the constructor installs over an inherited slot. The base's
 *             own implementation does not carry it.
 *
 * NAMING, in one place, because it is what makes the files read alike:
 *
 *   Types          PascalCase, as in Java: Player, TileId, MenuId.
 *   Enum constants PREFIX_NAME, the prefix being the enum's own name:
 *                  TILE_GRASS, ENTITY_PLAYER, ITEM_TOOL, TOOL_AXE.
 *   Methods        lowercase class name, an underscore, the Java name in
 *                  snake_case: player_find_start_pos(). The receiver is
 *                  always called `this`.
 *   Static fields  class_camelCase for variables (game_gameTime) and
 *                  CLASS_NAME for constants (TOOLITEM_MAX_LEVEL).
 *   Members        camelCase, the Java name unchanged.
 *   Files          the class name in snake_case: power_glove_item.c.
 *                  Guards are the path in capitals: ENTITY_MOB_H_.
 *
 * There is deliberately no marker for struct members. C has no member level
 * access control, so a macro there could only ever be a comment pretending
 * to be a keyword. Every class that must be embedded by value (the whole
 * inheritance chain, plus ArrayList and Random) keeps a fully visible
 * struct; the classes that nothing embeds are genuinely opaque instead.
 *
 * WHAT IS MISSING, AND WHY
 *
 *   extends   C cannot express it usefully. It could only expand to a
 *             member name, and two levels of inheritance would then read
 *             `this->super.super.x`, which is further from Java than
 *             naming the base after its class: `this->mob.entity.x`.
 *             Inheritance is still the first-member rule, just written out.
 *
 *   this      Not a macro: it is the name every method gives its receiver,
 *             which C accepts as an ordinary identifier.
 */

#ifndef UTILS_JAVALANG_H_
#define UTILS_JAVALANG_H_ 1

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>

/* ---- Access modifiers -------------------------------------------------- */

/** Belongs to the class API: declared in the header. */
#define PUBLIC

/** Internal to this class's .c file. File scope only. */
#define PRIVATE   static

/** Shared by every instance rather than per object. File scope only. */
#define STATIC    static

/** Cannot be reassigned or written through. */
#define FINAL     const
#define final     const

/** Replaces a method of the base class. Documentation only. */
#define OVERRIDE

/* ---- Primitive types --------------------------------------------------- */

/**
 * Java's `boolean`. The port originally used plain `char` for every
 * predicate; the type is `int` now so boolean fields align to 4 bytes
 * like their Java counterparts. Values are still 0/1, so this is a
 * drop-in change with no behaviour difference.
 */
typedef int boolean;

#ifndef true
#define true   1
#endif /* true */

#ifndef false
#define false  0
#endif /* false */

/** Java's `null`. */
#ifndef null
#define null   NULL
#endif /* null */

/**
 * Java's `byte`, but unsigned. Minicraft's Java reads every byte[] through
 * `& 0xff` (tile ids, tile data, palette indices), so the port stores those
 * values as 0-255 directly and the mask disappears. The type is the same as
 * `unsigned char`, so it mixes freely with the SDL and libc APIs.
 */
typedef unsigned char byte;

/**
 * Java's `String`. Only for owned, mutable buffers: assigning a literal to
 * it draws -Wdiscarded-qualifiers, so literals stay `const char*`.
 */
typedef char* String;

/* ---- Arrays and java.lang.Math ------------------------------------------ */

/**
 * Java's `array.length`, for a real array (not a pointer to one): the
 * compiler folds it to a constant, so it costs nothing.
 *
 *     for (int i = 0; i < array_length(sources); ++i) { ... }
 */
#define array_length(a)     (sizeof(a) / sizeof((a)[0]))

/**
 * Math.min / Math.max / Math.abs / Math.clamp for ints. They are inline
 * functions, not macros, so an argument is evaluated exactly once, and at
 * -O2 they compile to the same code as the hand-written comparison.
 *
 * math_clamp() lowers to `lo` first and then caps at `hi`, which is what
 * the two `if` statements it replaces did: when `hi < lo`, `hi` wins.
 */
STATIC inline int math_min(int a, int b)             { return a < b ? a : b; }
STATIC inline int math_max(int a, int b)             { return a > b ? a : b; }
STATIC inline int math_abs(int a)                    { return a < 0 ? -a : a; }
STATIC inline int math_clamp(int v, int lo, int hi)  { v = v < lo ? lo : v; return v > hi ? hi : v; }

/* ---- java.lang.String --------------------------------------------------- */

/**
 * String.format() into a fixed buffer: snprintf() sized by the array itself,
 * so the text can never run past the end and the size can never drift out of
 * step with the declaration. `buf` must be an array, not a pointer: a pointer
 * would make sizeof() lie, so that is rejected at compile time.
 *
 *     char text[16];
 *     string_format(text, "%d/%d", have, need);
 */
#define string_format(buf, ...) \
    ((void) sizeof(char[1 - 2 * !!__builtin_types_compatible_p(__typeof__(buf), __typeof__(&(buf)[0]))]), \
     snprintf((buf), sizeof(buf), __VA_ARGS__))

/* Assigning a String to a fixed buffer: the truncating `buf = value`. */
#define string_copy(buf, value)   string_format(buf, "%s", value)

/* ---- Overloading ------------------------------------------------------- */

/**
 * C has no overloads, but Java's Minicraft uses them in a handful of
 * places: Entity.hurt and Mob.hurt (a Mob or a Tile can be the source),
 * Inventory.add (with or without a slot), Color.get (one shade triple or
 * four), Player.use, and the Tile.hurt families. Three macros stand in.
 *
 *   LANG_OVERLOAD(prefix, ...)  dispatches on how many arguments there
 *                   are: it glues the count to the prefix, so
 *                   LANG_OVERLOAD(add, a, b) becomes add_2(a, b). Use it
 *                   through a small wrapper macro, which is the name the
 *                   rest of the code calls:
 *
 *                       #define inventory_add(...) \
 *                           LANG_OVERLOAD(inventory_add, __VA_ARGS__)
 *
 *                   so that inventory_add(&inv, item) becomes add_2 and
 *                   inventory_add(&inv, 0, item) becomes add_3.
 *
 *                   The per-arity implementations are usually PRIVATE and
 *                   are named only in the header comment; callers see one
 *                   name, exactly as in Java.
 *
 *   LANG_FIRST(...) hands back the first argument, so that _Generic can
 *                   choose an implementation from the type of that
 *                   argument. This is the one to reach for when two
 *                   overloads take the same number of arguments and differ
 *                   only in the type of one of them.
 *
 *                       #define game_set_menu(m)                      \
 *                           _Generic((m),                             \
 *                               MenuId: game_set_menu_id,            \
 *                               int:     game_set_menu_id,            \
 *                               default: game_set_menu_obj)(m)
 *
 *                   Two details make it work, and both are easy to get
 *                   wrong:
 *
 *                   - the branches hold the *function name*, never a call.
 *                     GCC type-checks every branch, selected or not, so a
 *                     branch written as `game_set_menu_id((m))` is checked
 *                     even when `m` is a pointer, and the build fails. The
 *                     call goes on the outside, applied to whichever
 *                     function the type picks.
 *                   - enumeration *constants* are of type int in C, not of
 *                     the enum type, so `MENU_TITLE` needs an `int:` branch
 *                     next to the `MenuId:` one for variables.
 *
 *                   The overloads may then take different parameter types,
 *                   which is the whole point.
 *
 *   LANG_NARG(...)  counts its arguments, from 1 to 8. It is the engine
 *                   under LANG_OVERLOAD and is also useful on its own.
 *
 * One thing none of them can do is overload a method slot: a struct member
 * has a single fixed signature, so a class that Java overloads still needs
 * one slot per signature (`hurt` and `hurt_tile`, say). What the macros buy
 * is a single name at the call site that picks the right slot, virtual
 * dispatch included.
 */
#define LANG_NARG(...)                         LANG_NARG_(__VA_ARGS__, 8, 7, 6, 5, 4, 3, 2, 1)
#define LANG_NARG_(_1, _2, _3, _4, _5, _6, _7, _8, N, ...)   N

#define LANG_CAT(a, b)                         LANG_CAT_(a, b)
#define LANG_CAT_(a, b)                        a ## b

#define LANG_OVERLOAD(prefix, ...)             LANG_CAT(prefix ## _, LANG_NARG(__VA_ARGS__))(__VA_ARGS__)

#define LANG_FIRST(first, ...)                 first

/* ---- Allocation -------------------------------------------------------- */

/**
 * Allocates one zeroed instance of `type`. It does NOT run the constructor:
 * call it yourself, exactly as Java calls the constructor after allocating.
 *
 *     Player* p = new(Player);
 *     player_create(p);
 */
#define new(type)           ((type*) calloc(1, sizeof(type)))

/** Allocates a zeroed array of `n` elements of `type`. */
#define new_array(type, n)  ((type*) calloc((size_t) (n), sizeof(type)))

/** Frees `obj` and clears the pointer, so a second delete is harmless. */
#define delete(obj)         do { free((void*) (obj)); (obj) = null; } while (0)

#endif /* UTILS_JAVALANG_H_ */
