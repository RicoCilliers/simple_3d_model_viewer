#ifndef Simple3dModelViewer_Matrix_h
#define Simple3dModelViewer_Matrix_h
/*
    The few matrix operations the camera needs. Only the viewer uses them, what
    the loaders need is in Mesh.h.
*/

#include <cmath>

#include "Mesh.h"

/** @brief 4x4 matrix, stored column by column like OpenGL expects. Identity by
    default. */
struct Matrix {
    float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
};

/** @brief The transformation that applies @p b first and @p a second */
inline Matrix operator*(const Matrix& a, const Matrix& b) {
    Matrix out;
    for(int column = 0; column != 4; ++column)
        for(int row = 0; row != 4; ++row) {
            out.m[column][row] = 0.0f;
            for(int i = 0; i != 4; ++i)
                out.m[column][row] += a.m[i][row]*b.m[column][i];
        }
    return out;
}

/** @brief Rotate and scale @p v, without the translation */
inline Vec3 transformVector(const Matrix& a, const Vec3& v) {
    return {a.m[0][0]*v.x + a.m[1][0]*v.y + a.m[2][0]*v.z,
            a.m[0][1]*v.x + a.m[1][1]*v.y + a.m[2][1]*v.z,
            a.m[0][2]*v.x + a.m[1][2]*v.y + a.m[2][2]*v.z};
}

inline Vec3 transformPoint(const Matrix& a, const Vec3& v) {
    return transformVector(a, v) + Vec3{a.m[3][0], a.m[3][1], a.m[3][2]};
}

inline Matrix translation(const Vec3& v) {
    Matrix out;
    out.m[3][0] = v.x;
    out.m[3][1] = v.y;
    out.m[3][2] = v.z;
    return out;
}

inline Matrix scaling(float factor) {
    Matrix out;
    out.m[0][0] = out.m[1][1] = out.m[2][2] = factor;
    return out;
}

inline float radians(float degrees) { return degrees*3.14159265f/180.0f; }

inline Matrix rotationX(float degrees) {
    const float s = std::sin(radians(degrees)), c = std::cos(radians(degrees));
    Matrix out;
    out.m[1][1] = c;
    out.m[1][2] = s;
    out.m[2][1] = -s;
    out.m[2][2] = c;
    return out;
}

inline Matrix rotationY(float degrees) {
    const float s = std::sin(radians(degrees)), c = std::cos(radians(degrees));
    Matrix out;
    out.m[0][0] = c;
    out.m[0][2] = -s;
    out.m[2][0] = s;
    out.m[2][2] = c;
    return out;
}

/** @brief Perspective projection with the camera looking along -Z
 *
 * @param tanHalfFov    tangent of half of the vertical field of view
 * @param aspectRatio   width divided by height
 */
inline Matrix perspective(float tanHalfFov, float aspectRatio, float near_, float far_) {
    Matrix out;
    out.m[0][0] = 1.0f/(tanHalfFov*aspectRatio);
    out.m[1][1] = 1.0f/tanHalfFov;
    out.m[2][2] = (near_ + far_)/(near_ - far_);
    out.m[2][3] = -1.0f;
    out.m[3][2] = 2.0f*near_*far_/(near_ - far_);
    out.m[3][3] = 0.0f;
    return out;
}

#endif
