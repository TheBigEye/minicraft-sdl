/*
 * m7math.h - Vec2 / Vec3: the geometry the Mode 7 camera works in.
 *
 * These are value types, not classes. Java's Minicraft has no vector type at
 * all - its world is an integer tile grid, and everything it draws is a
 * screen rectangle - so the 3D mode has no vocabulary to inherit from there.
 * What it does have is the vocabulary of the renderer it was modelled on,
 * Prelude of the Chambered, whose Java source is full of `double x, y, z`
 * triples passed by value.
 *
 * Passing them by value is what keeps the rasterisers inside
 * Camera.project() cheap enough to inline: a Vec3 that has to be allocated
 * and dereferenced is a cache miss per vertex, and there are four per wall
 * face. The struct stays plain and fully visible for that reason, and the
 * handful of operations below are PRIVATE inline helpers rather than
 * methods, exactly as Java's JIT would flatten them.
 *
 * All coordinates are in blocks (1 block = 16 game pixels). +x is east,
 * +z is south, +y is up.
 */
#ifndef GFX_3D_M7MATH_H_
#define GFX_3D_M7MATH_H_ 1

typedef struct Vec2 {
    double x, z;
} Vec2;


typedef struct Vec3 {
    double x, y, z;
} Vec3;


static inline Vec2 vec2_make(double x, double z) {
    Vec2 v;

    v.x = x;
    v.z = z;

    return v;
}


static inline Vec3 vec3_make(double x, double y, double z) {
    Vec3 v;

    v.x = x;
    v.y = y;
    v.z = z;

    return v;
}


static inline Vec3 vec3_add(Vec3 a, Vec3 b) {
    return vec3_make(a.x + b.x, a.y + b.y, a.z + b.z);
}


static inline Vec3 vec3_sub(Vec3 a, Vec3 b) {
    return vec3_make(a.x - b.x, a.y - b.y, a.z - b.z);
}


static inline Vec3 vec3_scale(Vec3 a, double s) {
    return vec3_make(a.x * s, a.y * s, a.z * s);
}


static inline double vec3_dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}


/* Cross product, used for the cloud domes' and cave ceilings' normals. */
static inline Vec3 vec3_cross(Vec3 a, Vec3 b) {
    return vec3_make(a.y * b.z - a.z * b.y,
                     a.z * b.x - a.x * b.z,
                     a.x * b.y - a.y * b.x);
}


static inline Vec3 vec3_normalize(Vec3 a) {
    double len = a.x * a.x + a.y * a.y + a.z * a.z;

    if (len < 1e-12) return vec3_make(0.0, 1.0, 0.0);

    len = 1.0 / __builtin_sqrt(len);

    return vec3_make(a.x * len, a.y * len, a.z * len);
}

#endif /* GFX_3D_M7MATH_H_ */
