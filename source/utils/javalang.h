/*
 * javalang.h - A vocabulary layer that lets this C port read like Java.
 *
 * Minicraft's Java source uses `public`, `private`, `static`, `final`, `boolean`,
 * `true`, `false`, `null`, `this` and `new`. C has no equivalent for most of them,
 * so this header supplies what can be supplied and says what cannot.
 *
 * ACCESS MODIFIERS
 *
 *   PUBLIC    Expands to nothing. Marks a declaration that belongs to the class
 *             API, that is, one that appears in the header.
 *
 *   PRIVATE   Compiles to `static`. Use it at FILE SCOPE, in front of the helpers
 *             a class keeps to itself. Never inside a struct: `static` is illegal
 *             there, so the compiler catches the slip.
 *
 *   STATIC    Compiles to `static` as well. At file scope it marks the members
 *             Java would call static, shared by every instance rather than per
 *             object.
 *
 *   FINAL     Compiles to `const`.
 *
 *   OVERRIDE  Expands to nothing. Java's @Override: put it in front of a function
 *             that replaces a method of the base class, that is, one the
 *             constructor installs over an inherited slot. The base's own
 *             implementation does not carry it.
 *
 * METHODS AND LOOPS
 *
 *   method(f)         The type of a method slot: a pointer to a function with the
 *                     signature `f` was declared with. A class declares each
 *                     method ONCE, as the prototype of its base implementation,
 *                     and the struct slot takes its type from that prototype, so
 *                     there is no typedef per method.
 *
 *   override(o, m, f) @Override in a constructor: installs `f` in slot `m` of
 *                     object `o`, converting it to the slot's own type.
 *
 *   override_all(o, class, m1, m2, ...)
 *                     One override() per name, each implementation being
 *                     `class_m`: the naming rule below already says what the
 *                     function is called, so it is not written twice.
 *
 *   implement(o, m, f), implement_all(o, class, m1, m2, ...)
 *                     The same two, for the class that declares the methods (its
 *                     constructor installs the base implementations).
 *
 *   for_each(T, e, list)   Java's `for (T e : list)`, for an ArrayList.
 *
 * NAMING, in one place, because it is what makes the files read alike:
 *
 *   Types          PascalCase, as in Java: Player, TileId, MenuId.
 *   Enum constants PREFIX_NAME, the prefix being the enum's own name:
 *                  TILE_GRASS, ENTITY_PLAYER, ITEM_TOOL, TOOL_AXE.
 *   Methods        lowercase class name, an underscore, the Java name in
 *                  snake_case: player_find_start_pos(). The receiver is always
 *                  called `this`.
 *   Static fields  class_camelCase for variables (game_gameTime) and CLASS_NAME
 *                  for constants (TOOLITEM_MAX_LEVEL).
 *   Members        camelCase, the Java name unchanged.
 *   Files          the class name in snake_case: power_glove_item.c. Guards are
 *                  the path in capitals: ENTITY_MOB_H_.
 *
 * Struct members have no marker. C has no member level access control, so a macro
 * there could only ever be a comment pretending to be a keyword. Every class that
 * must be embedded by value (the whole inheritance chain, plus ArrayList and
 * Random) keeps a fully visible struct; classes nothing embeds are genuinely
 * opaque.
 *
 * WHAT IS MISSING, AND WHY
 *
 *   extends   C cannot express it usefully. It could only expand to a member name,
 *             and two levels of inheritance would read `this->super.super.x`,
 *             further from Java than naming the base after its class:
 *             `this->mob.entity.x`. Inheritance is still the first-member rule,
 *             written out.
 *
 *   this      Not a macro: it is the name every method gives its receiver, which C
 *             accepts as an ordinary identifier.
 */

#ifndef UTILS_JAVALANG_H_
#define UTILS_JAVALANG_H_ 1

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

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
#ifdef __INTELLISENSE__
    #define string_format(buf, ...)   snprintf((buf), sizeof(buf), __VA_ARGS__)
#else
    #define string_format(buf, ...) \
        ((void) sizeof(char[1 - 2 * !!__builtin_types_compatible_p(__typeof__(buf), __typeof__(&(buf)[0]))]), \
         snprintf((buf), sizeof(buf), __VA_ARGS__))
#endif /* __INTELLISENSE__ */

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
 *                   1. The branches hold the *function name*, never a call.
 *                      GCC type-checks every branch, selected or not, so a
 *                      branch written as `game_set_menu_id((m))` is checked
 *                      even when `m` is a pointer, and the build fails. The
 *                      call goes on the outside, applied to whichever
 *                      function the type picks.
 *                   2. Enumeration *constants* are of type int in C, not of
 *                      the enum type, so `MENU_TITLE` needs an `int:` branch
 *                      next to the `MenuId:` one for variables.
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

/* ---- Methods ----------------------------------------------------------- */

/*
 * Java declares a method once, in the class. The C port declares it once too:
 * the prototype of the base implementation is the declaration, and the slot
 * in the struct is typed after it, so that the signature never has to be
 * written a second time (as a typedef) or named at the call that overrides it.
 *
 *     PUBLIC void entity_tick(Entity* this);          // the declaration
 *
 *     struct Entity {
 *         method(entity_tick) tick;                    // void (*tick)(Entity*)
 *     };
 *
 * The prototype has to come before the struct; nothing else is needed.
 */
/*
 * IntelliSense (the VS Code C/C++ extension) is not always in GNU mode, where
 * it does not know __typeof__ or the __builtin_* functions used below, and then
 * reports "identifier __typeof__ is undefined", a struct with "no field", and
 * "operator -> applied to int" on every use of these macros. It defines
 * __INTELLISENSE__, so it gets simpler definitions that need no extension and
 * every real compiler keeps the checked ones. The price is only that the
 * editor cannot check the signature of a slot: its type is "some function
 * taking a pointer first", so calls through slots that return something
 * other than int or void may be underlined there. The compilers catch those.
 */
#ifdef __INTELLISENSE__
    typedef int (*LangMethod)(void*, ...);

    typedef void* (*LangMethodPtr)(void*, ...);

    #define method(implementation)       LangMethod
    #define method_ptr(implementation)   LangMethodPtr
#else
    #define method(implementation)       __typeof__(implementation)*
    #define method_ptr(implementation)   method(implementation)
#endif /* __INTELLISENSE__ */

/* method_ptr() is method() for a slot that returns a pointer: only the editor
 * tells them apart (see above), so that `list->get(list, i)` is not flagged. */

/*
 * Java's @Override in a constructor: puts `implementation` in the slot
 * `slot` of `object`. A subclass method takes its own type as the receiver
 * (`AirWizard* this`) where the slot says `Entity* this`; the conversion is
 * made to the slot's type, taken from the slot itself, so no typedef is
 * named. A misspelt slot or implementation does not compile.
 *
 *     override(this->mob.entity, tick, airwizard_tick);
 *
 * `object` is the object (`this->mob.entity`) or a pointer variable (`this`);
 * it must be an lvalue, so `&this->mob.entity` is not accepted.
 */
#ifdef __INTELLISENSE__
    #define override(object, slot, implementation) \
        ((void) sizeof(object), (void) (implementation))
#else
    #define override(object, slot, implementation) \
        (LANG_OBJECT(object)->slot = (__typeof__(LANG_OBJECT(object)->slot)) (implementation))

    /* The object as a pointer, whether the caller wrote the object or a pointer
     * to it (GCC and Clang: type class 5 is "pointer"). */
    #define LANG_OBJECT(object) \
        __builtin_choose_expr(__builtin_classify_type(object) == 5, (object), &(object))
#endif /* __INTELLISENSE__ */

/*
 * Several overrides in one line, for the case the naming rule covers: the
 * implementation of method `m` for class `c` is called `c_m`.
 *
 *     override_all(this->mob.entity, airwizard, tick, render, die);
 *
 * is
 *
 *     override(this->mob.entity, tick,   airwizard_tick);
 *     override(this->mob.entity, render, airwizard_render);
 *     override(this->mob.entity, die,    airwizard_die);
 *
 * Up to sixteen methods per call.
 */
#define override_all(object, prefix, ...) \
    LANG_CAT(LANG_OVERRIDE_, LANG_COUNT(__VA_ARGS__))(object, prefix, __VA_ARGS__)

/*
 * The same two, for the class that DECLARES the methods: its constructor puts
 * the base implementations in their slots (the method bodies of a Java class,
 * as opposed to the overrides of a subclass). They are the same macros under
 * the name that says what is happening, so no @Override is implied.
 *
 *     implement_all(this, entity, tick, render, die);    // entity_tick, ...
 */
#define implement(object, slot, implementation)   override(object, slot, implementation)
#define implement_all(object, prefix, ...)        override_all(object, prefix, __VA_ARGS__)

#define LANG_COUNT(...) \
    LANG_COUNT_(__VA_ARGS__, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0)
#define LANG_COUNT_(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16, N, ...) N

#define LANG_OVERRIDE_ONE(o, c, m)       override(o, m, LANG_CAT(c, LANG_CAT(_, m)));
#define LANG_OVERRIDE_1(o, c, m)         LANG_OVERRIDE_ONE(o, c, m)
#define LANG_OVERRIDE_2(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_1(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_3(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_2(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_4(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_3(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_5(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_4(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_6(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_5(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_7(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_6(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_8(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_7(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_9(o, c, m, ...)    LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_8(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_10(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_9(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_11(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_10(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_12(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_11(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_13(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_12(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_14(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_13(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_15(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_14(o, c, __VA_ARGS__)
#define LANG_OVERRIDE_16(o, c, m, ...)   LANG_OVERRIDE_ONE(o, c, m) LANG_OVERRIDE_15(o, c, __VA_ARGS__)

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

/* ---- java.lang.String, owned copies ------------------------------------- */

/*
 * String.valueOf(int) / `"" + n`: a new heap String holding the number, for the
 * callers that hand it to an owner (TextParticle frees its message). The buffer
 * is 16 bytes, which holds any int (-2147483648 is 11 characters plus the NUL),
 * so the bounded snprintf() below cannot truncate. The caller owns the result.
 *
 *     String text = string_value_of(damage);
 */
STATIC inline String string_value_of(int value) {
    String text = new_array(char, 16);

    snprintf(text, 16, "%d", value);

    return text;
}

/*
 * `new String(value)`: a new heap copy of a C string, for the callers that need
 * a String they own, as Furniture owns its name. Replaces the allocate-and-
 * strcpy pair, which had to repeat the length. The caller owns the result.
 *
 *     furniture_create(this, string_new("Lantern"));
 */
STATIC inline String string_new(const char* value) {
    size_t length = strlen(value) + 1;
    String copy = new_array(char, length);

    memcpy(copy, value, length);

    return copy;
}

/* ---- java.util loops --------------------------------------------------- */

/*
 * Java's enhanced for over an ArrayList:
 *
 *     for_each(Entity*, e, level->entities) { e->tick(e); }
 *
 * is `for (Entity e : level.entities)`. `type` is the element's pointer type
 * and `list` an ArrayList or a pointer to one. The size is read on every
 * pass, as the hand-written loop did, so a list that grows in the body is
 * still walked to its end. `break`, `continue` and `return` behave as in any
 * loop. It cannot be used where the body removes elements from the list:
 * those loops need the index, and keep it.
 */
#ifdef __INTELLISENSE__
    #define for_each(type, var, list) \
        for (type var = (type) ((void) sizeof(list), null); var; var = null)
#else
    #define for_each(type, var, list) \
        for (int var##_index_ = 0, var##_stop_ = 0; \
             !var##_stop_ && var##_index_ < LANG_LIST(list)->size; ++var##_index_) \
            for (type var = (type) LANG_LIST(list)->elements[var##_index_], *var##_once_ = (void*) 1; \
                 var##_once_ ? (var##_stop_ = 1, 1) : 0; var##_once_ = null, var##_stop_ = 0)

    /* The list as a pointer, whether the caller wrote the list or a pointer to
     * it (GCC and Clang: type class 5 is "pointer"). */
    #define LANG_LIST(list) \
        __builtin_choose_expr(__builtin_classify_type(list) == 5, (list), &(list))
#endif /* __INTELLISENSE__ */

#endif /* UTILS_JAVALANG_H_ */
