#include "PhongShader.h"

#include <cstdio>

#include "Matrix.h"

namespace {

/* Vertex stage: transform the position and hand the per-vertex lighting vectors
   to the fragment stage, in view space, where the camera is at the origin and
   the lights stay put while the model turns: a key light from the top right and
   a dimmer, cooler fill light from the opposite side. */
constexpr const char* VertexShaderSource = R"(#version 330 core
layout(location = 0) in vec4 position;
layout(location = 1) in vec3 normal;

uniform mat4 transformationMatrix;
uniform mat4 projectionMatrix;

const vec3 lightPositions[2] = vec3[](vec3(4.0, 5.0, 7.0), vec3(-6.0, -2.0, 4.0));

out vec3 transformedNormal;
out vec3 lightDirections[2];
out vec3 cameraDirection;

void main() {
    vec4 transformedPosition4 = transformationMatrix*position;
    vec3 transformedPosition = transformedPosition4.xyz/transformedPosition4.w;

    /* Fine for normals too, as the scale is the same along all axes */
    transformedNormal = mat3(transformationMatrix)*normal;
    for(int i = 0; i < 2; ++i)
        lightDirections[i] = normalize(lightPositions[i] - transformedPosition);
    cameraDirection = -transformedPosition;

    gl_Position = projectionMatrix*transformedPosition4;
}
)";

/* Ambient term plus, per light, a diffuse term and -- only where the surface
   faces the light -- a specular one */
constexpr const char* FragmentShaderSource = R"(#version 330 core
in vec3 transformedNormal;
in vec3 lightDirections[2];
in vec3 cameraDirection;

const vec3 ambientColor = vec3(0.14, 0.14, 0.16);
const vec3 diffuseColor = vec3(0.85, 0.78, 0.70);
const vec3 specularColor = vec3(0.5);
const float shininess = 60.0;
const vec3 lightColors[2] = vec3[](vec3(1.0, 0.98, 0.94), vec3(0.35, 0.4, 0.5));

out vec4 fragmentColor;

void main() {
    vec3 color = ambientColor;

    /* No normal means flat shading: the screen-space derivatives of the position
       span the triangle, and their cross product always faces the camera */
    vec3 normal = dot(transformedNormal, transformedNormal) > 0.0 ?
        normalize(transformedNormal) :
        normalize(cross(dFdx(cameraDirection), dFdy(cameraDirection)));
    vec3 camera = normalize(cameraDirection);
    for(int i = 0; i < 2; ++i) {
        vec3 lightDirection = normalize(lightDirections[i]);
        float intensity = max(0.0, dot(normal, lightDirection));
        color += diffuseColor*lightColors[i]*intensity;

        if(intensity > 0.001) {
            vec3 reflection = reflect(-lightDirection, normal);
            float specularity = clamp(pow(max(0.0, dot(camera, reflection)), shininess), 0.0, 1.0);
            color += specularColor*specularity;
        }
    }

    fragmentColor = vec4(color, 1.0);
}
)";

GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    return shader;
}

}  // namespace

bool PhongShader::create() {
    const GLuint vertex = compile(GL_VERTEX_SHADER, VertexShaderSource);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, FragmentShaderSource);
    _program = glCreateProgram();
    glAttachShader(_program, vertex);
    glAttachShader(_program, fragment);
    glLinkProgram(_program);

    /* Linking fails if compiling did, so this covers both */
    GLint linked = GL_FALSE;
    glGetProgramiv(_program, GL_LINK_STATUS, &linked);
    if(!linked) {
        char log[1024] = "";
        glGetShaderInfoLog(vertex, sizeof(log), nullptr, log);
        std::fprintf(stderr, "%s", log);
        glGetShaderInfoLog(fragment, sizeof(log), nullptr, log);
        std::fprintf(stderr, "%s", log);
        glGetProgramInfoLog(_program, sizeof(log), nullptr, log);
        std::fprintf(stderr, "%s\n", log);
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    _transformationLocation = glGetUniformLocation(_program, "transformationMatrix");
    _projectionLocation = glGetUniformLocation(_program, "projectionMatrix");
    return linked;
}

void PhongShader::use(const Matrix& transformation, const Matrix& projection) const {
    glUseProgram(_program);
    glUniformMatrix4fv(_transformationLocation, 1, GL_FALSE, transformation.m[0]);
    glUniformMatrix4fv(_projectionLocation, 1, GL_FALSE, projection.m[0]);
}
