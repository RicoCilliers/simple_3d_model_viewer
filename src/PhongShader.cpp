#include "PhongShader.h"

#include <cstddef>

#include <Corrade/Utility/Assert.h>

#include <Magnum/GL/Shader.h>
#include <Magnum/GL/Version.h>

using namespace Corrade;
using namespace Magnum;

namespace Render {

namespace {

/* Vertex stage: transform the position and hand the per-vertex lighting vectors
   to the fragment stage, in view space -- the space the light positions are
   given in. */
constexpr const char* VertexShaderSource = R"(
layout(location = 0) in vec4 position;
layout(location = 5) in vec3 normal;

uniform mat4 transformationMatrix;
uniform mat4 projectionMatrix;
uniform mat3 normalMatrix;
uniform vec3 lightPositions[2];

out vec3 transformedNormal;
out vec3 lightDirections[2];
out vec3 cameraDirection;

void main() {
    vec4 transformedPosition4 = transformationMatrix*position;
    vec3 transformedPosition = transformedPosition4.xyz/transformedPosition4.w;

    transformedNormal = normalMatrix*normal;
    for(int i = 0; i < 2; ++i)
        lightDirections[i] = normalize(lightPositions[i] - transformedPosition);
    cameraDirection = -transformedPosition;

    gl_Position = projectionMatrix*transformedPosition4;
}
)";

/* Ambient term plus, per light, a diffuse term and -- only where the surface
   faces the light -- a specular one. The alpha of the light is divided across the
   lights, which is what the shader this replaces did. */
constexpr const char* FragmentShaderSource = R"(
in vec3 transformedNormal;
in vec3 lightDirections[2];
in vec3 cameraDirection;

uniform vec4 ambientColor;
uniform vec4 diffuseColor;
uniform vec4 specularColor;
uniform float shininess;
uniform vec4 lightColors[2];

out vec4 fragmentColor;

void main() {
    fragmentColor = ambientColor;

    /* No normal means flat shading: the screen-space derivatives of the position
       span the triangle, and their cross product always faces the camera */
    vec3 normal = dot(transformedNormal, transformedNormal) > 0.0 ?
        normalize(transformedNormal) :
        normalize(cross(dFdx(cameraDirection), dFdy(cameraDirection)));
    vec3 camera = normalize(cameraDirection);
    for(int i = 0; i < 2; ++i) {
        vec3 lightDirection = normalize(lightDirections[i]);
        float intensity = max(0.0, dot(normal, lightDirection));
        fragmentColor += vec4(diffuseColor.rgb*lightColors[i].rgb*intensity,
                              lightColors[i].a*diffuseColor.a/2.0);

        if(intensity > 0.001) {
            vec3 reflection = reflect(-lightDirection, normal);
            float specularity = clamp(pow(max(0.0, dot(camera, reflection)), shininess), 0.0, 1.0);
            fragmentColor += vec4(specularColor.rgb*specularity, specularColor.a);
        }
    }
}
)";

}  // namespace

PhongShader::PhongShader() {
    GL::Shader vertex{GL::Version::GL330, GL::Shader::Type::Vertex};
    vertex.addSource(VertexShaderSource);
    GL::Shader fragment{GL::Version::GL330, GL::Shader::Type::Fragment};
    fragment.addSource(FragmentShaderSource);

    /* Compile first: attaching a shader that has not been compiled yet and
       linking right away produces a program with nothing in it */
    CORRADE_INTERNAL_ASSERT_OUTPUT(vertex.compile());
    CORRADE_INTERNAL_ASSERT_OUTPUT(fragment.compile());

    attachShader(vertex);
    attachShader(fragment);
    CORRADE_INTERNAL_ASSERT_OUTPUT(link());

    _projectionMatrixLocation = uniformLocation("projectionMatrix");
    _transformationMatrixLocation = uniformLocation("transformationMatrix");
    _normalMatrixLocation = uniformLocation("normalMatrix");
    _lightPositionsLocation = uniformLocation("lightPositions");
    _lightColorsLocation = uniformLocation("lightColors");
    _ambientColorLocation = uniformLocation("ambientColor");
    _diffuseColorLocation = uniformLocation("diffuseColor");
    _specularColorLocation = uniformLocation("specularColor");
    _shininessLocation = uniformLocation("shininess");
}

PhongShader& PhongShader::setProjectionMatrix(const Matrix4& matrix) {
    setUniform(_projectionMatrixLocation, matrix);
    return *this;
}

PhongShader& PhongShader::setTransformationMatrix(const Matrix4& matrix) {
    setUniform(_transformationMatrixLocation, matrix);
    return *this;
}

PhongShader& PhongShader::setNormalMatrix(const Matrix3& matrix) {
    setUniform(_normalMatrixLocation, matrix);
    return *this;
}

PhongShader& PhongShader::setLightPositions(const Containers::ArrayView<const Vector3> positions) {
    for(std::size_t i = 0; i != positions.size(); ++i)
        setUniform(_lightPositionsLocation + Int(i), positions[i]);
    return *this;
}

PhongShader& PhongShader::setLightPositions(const std::initializer_list<Vector3> positions) {
    return setLightPositions(Containers::ArrayView<const Vector3>{positions.begin(), positions.size()});
}

PhongShader& PhongShader::setLightColors(const Containers::ArrayView<const Color4> colors) {
    for(std::size_t i = 0; i != colors.size(); ++i)
        setUniform(_lightColorsLocation + Int(i), colors[i]);
    return *this;
}

PhongShader& PhongShader::setLightColors(const std::initializer_list<Color4> colors) {
    return setLightColors(Containers::ArrayView<const Color4>{colors.begin(), colors.size()});
}

PhongShader& PhongShader::setAmbientColor(const Color4& color) {
    setUniform(_ambientColorLocation, color);
    return *this;
}

PhongShader& PhongShader::setDiffuseColor(const Color4& color) {
    setUniform(_diffuseColorLocation, color);
    return *this;
}

PhongShader& PhongShader::setSpecularColor(const Color4& color) {
    setUniform(_specularColorLocation, color);
    return *this;
}

PhongShader& PhongShader::setShininess(const Float shininess) {
    setUniform(_shininessLocation, shininess);
    return *this;
}

void PhongShader::draw(GL::Mesh& mesh) {
    GL::AbstractShaderProgram::draw(mesh);
}

}  // namespace Render
