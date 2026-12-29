#ifndef Simple3dModelViewer_Shader_h
#define Simple3dModelViewer_Shader_h
/*
    Compiling GLSL.
*/

#include <glad/gl.h>

/** @brief Compile and link a shader program
 *
 * Returns 0 if the driver refuses it, after printing the reason.
 */
GLuint createProgram(const char* vertexSource, const char* fragmentSource);

#endif
