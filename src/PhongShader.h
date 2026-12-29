#ifndef Simple3dModelViewer_PhongShader_h
#define Simple3dModelViewer_PhongShader_h
/*
    Phong shading with two point lights and a fixed material.

    The vertex attributes are the position at location 0 and the normal at
    location 1. Without a normal, or with a zero one, the triangle is shaded flat.
*/

#include <glad/gl.h>

struct Matrix;

class PhongShader {
    public:
        /** Compile the shader. Needs an OpenGL context; returns @cpp false @ce
            if the driver refuses it. */
        bool create();

        /** Make this the shader that draws, with these matrices
         *
         * @param transformation    from the model to the camera. It may scale,
         *      but only by the same factor along all axes.
         * @param projection        from the camera to the screen
         */
        void use(const Matrix& transformation, const Matrix& projection) const;

    private:
        GLuint _program = 0;
        GLint _transformationLocation = -1;
        GLint _projectionLocation = -1;
};

#endif
