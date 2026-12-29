#ifndef Simple3dModelViewer_Mesh_h
#define Simple3dModelViewer_Mesh_h
/*
    The mesh every loader produces and the viewer draws, plus the few vector
    operations the loaders need.

    Deliberately free of any library type, so a loader depends on nothing but
    the standard library and its own format parser.
*/

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

/** @brief Two-component vector, zero-initialized */
struct Vec2 {
    float x = 0.0f, y = 0.0f;
};

/** @brief Three-component vector, zero-initialized */
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

/* The arrays are uploaded to the GPU as they are, so no padding is allowed */
static_assert(sizeof(Vec2) == 2*sizeof(float), "Vec2 has to be tightly packed");
static_assert(sizeof(Vec3) == 3*sizeof(float), "Vec3 has to be tightly packed");

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(const Vec3& a, float b) { return {a.x*b, a.y*b, a.z*b}; }
inline Vec3 operator/(const Vec3& a, float b) { return {a.x/b, a.y/b, a.z/b}; }

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y*b.z - a.z*b.y,
            a.z*b.x - a.x*b.z,
            a.x*b.y - a.y*b.x};
}

/** @brief The smaller of each component */
inline Vec3 min(const Vec3& a, const Vec3& b) {
    return {b.x < a.x ? b.x : a.x, b.y < a.y ? b.y : a.y, b.z < a.z ? b.z : a.z};
}

/** @brief The larger of each component */
inline Vec3 max(const Vec3& a, const Vec3& b) {
    return {b.x > a.x ? b.x : a.x, b.y > a.y ? b.y : a.y, b.z > a.z ? b.z : a.z};
}

inline float length(const Vec3& a) {
    return std::sqrt(a.x*a.x + a.y*a.y + a.z*a.z);
}

/** @brief @p a scaled to unit length, or +Z if it has no direction at all */
inline Vec3 normalizedOrZ(const Vec3& a) {
    const float l = length(a);
    return l > 0.0f ? a/l : Vec3{0.0f, 0.0f, 1.0f};
}

/** @brief Triangle mesh */
struct Mesh {
    std::vector<Vec3> positions;
    /** Either empty or as many as there are positions. A vertex with a zero
        normal, or a mesh without any, is drawn flat-shaded: the fragment shader
        works the normal out from the triangle, so a loader doesn't have to
        store one per corner. */
    std::vector<Vec3> normals;
    /** Either empty or as many as there are positions */
    std::vector<Vec2> textureCoordinates;
    /** Three per triangle. Empty if every three positions are a triangle. */
    std::vector<std::uint32_t> indices;
    /** Whether Z points up in the file instead of Y */
    bool zUp = false;

    std::size_t triangleCount() const {
        return (indices.empty() ? positions.size() : indices.size())/3;
    }
};

#endif
