#ifndef Simple3dModelViewer_PhongShader_h
#define Simple3dModelViewer_PhongShader_h
/*
    Blinn-Phong shading with two point lights, written for this viewer instead of
    using Magnum::Shaders::Phong.

    It replaces exactly the subset of that shader which the viewer used: the same
    setter names, the same uniforms and the same maths, so the rendered image is
    unchanged. Vertex attributes are expected at location 0 (position) and 5
    (normal), which is what MeshTools::compile() binds them to -- that is the
    Magnum convention, and the reason for those two numbers.
*/

#include <initializer_list>

#include <Corrade/Containers/ArrayView.h>

#include <Magnum/GL/AbstractShaderProgram.h>
#include <Magnum/GL/Mesh.h>
#include <Magnum/Magnum.h>
#include <Magnum/Math/Color.h>
#include <Magnum/Math/Matrix3.h>
#include <Magnum/Math/Matrix4.h>
#include <Magnum/Math/Vector3.h>

namespace Render {

class PhongShader: public Magnum::GL::AbstractShaderProgram {
    public:
        /** Number of lights, matching the array sizes in the GLSL */
        constexpr static Magnum::UnsignedInt LightCount = 2;

        explicit PhongShader();

        PhongShader& setProjectionMatrix(const Magnum::Matrix4& matrix);
        PhongShader& setTransformationMatrix(const Magnum::Matrix4& matrix);
        PhongShader& setNormalMatrix(const Magnum::Matrix3& matrix);
        PhongShader& setLightPositions(Corrade::Containers::ArrayView<const Magnum::Vector3> positions);
        PhongShader& setLightPositions(std::initializer_list<Magnum::Vector3> positions);
        PhongShader& setLightColors(Corrade::Containers::ArrayView<const Magnum::Color4> colors);
        PhongShader& setLightColors(std::initializer_list<Magnum::Color4> colors);
        PhongShader& setAmbientColor(const Magnum::Color4& color);
        PhongShader& setDiffuseColor(const Magnum::Color4& color);
        PhongShader& setSpecularColor(const Magnum::Color4& color);
        PhongShader& setShininess(Magnum::Float shininess);

        void draw(Magnum::GL::Mesh& mesh);

    private:
        Magnum::Int _projectionMatrixLocation,
            _transformationMatrixLocation,
            _normalMatrixLocation,
            _lightPositionsLocation,
            _lightColorsLocation,
            _ambientColorLocation,
            _diffuseColorLocation,
            _specularColorLocation,
            _shininessLocation;
};

}  // namespace Render

#endif
