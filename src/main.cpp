/*
    Simple 3D model viewer -- displays a single .obj file in a window.

    Controls:
        drop an .obj file       load it
        left mouse button drag  orbit
        mouse wheel             zoom
        R                       reset the camera
        Esc                     quit
*/

#include "ObjLoader.h"

#include <cstddef>
#include <string>
#include <utility>

#include <Corrade/Containers/Optional.h>
#include <Corrade/Containers/StridedArrayView.h>
#include <Corrade/Utility/Debug.h>

#include <Magnum/GL/DefaultFramebuffer.h>
#include <Magnum/GL/Mesh.h>
#include <Magnum/GL/Renderer.h>
#include <Magnum/Math/Color.h>
#include <Magnum/Math/Functions.h>
#include <Magnum/Math/Matrix4.h>
#include <Magnum/Math/Vector2.h>
#include <Magnum/MeshTools/Compile.h>
#include <Magnum/Platform/Sdl2Application.h>
#include <Magnum/Shaders/Phong.h>
#include <Magnum/Trade/MeshData.h>

/* Has to come after Magnum/Platform/Sdl2Application.h, which defines
   SDL_MAIN_HANDLED so SDL doesn't rename our main() to SDL_main() */
#include <SDL2/SDL.h>

using namespace Magnum;

namespace {

/**
 * @brief Model viewer application
 *
 * Draws a single Phong-shaded mesh. The model is centered at the origin and
 * scaled into a unit sphere when loaded, so one fixed camera setup works for
 * any model regardless of its original units or position.
 */
class ModelViewer: public Platform::Application {
    public:
        explicit ModelViewer(const Arguments& arguments);

    private:
        void drawEvent() override;
        void viewportEvent(ViewportEvent& event) override;
        void keyPressEvent(KeyEvent& event) override;
        void mouseMoveEvent(MouseMoveEvent& event) override;
        void mouseScrollEvent(MouseScrollEvent& event) override;
        /* Magnum 2020.06 has no drop event, so raw SDL events are handled here.
           This is called only for events that Magnum's own callbacks above
           didn't consume; it's a private virtual in the base class, which is
           fine to override (access control doesn't apply to overrides). */
        void anyEvent(SDL_Event& event) override;

        /** Load @p filename, replacing the current model; returns @cpp false @ce
            if the file couldn't be loaded, in which case nothing is changed */
        bool loadModel(const std::string& filename);

        GL::Mesh _mesh;

        /** CPU-side copy of the loaded mesh, so positions, normals and
            texture coordinates stay accessible (the GL::Mesh above lives only
            on the GPU) */
        Containers::Optional<Trade::MeshData> _meshData;

        /** Phong shader with two light sources (the default is one) */
        Shaders::Phong _shader{Shaders::Phong::Flags{}, 2};

        /** Transformation centering the model at origin and scaling it into a
            unit-radius sphere */
        Matrix4 _model{Math::IdentityInit};

        /** Size of the framebuffer, for the projection aspect ratio. Updated in
            viewportEvent(); initialized to the requested window size so the
            very first frame is correct even if no event arrived yet. */
        Vector2i _viewport{1280, 720};

        /** Camera as a point on the +Z axis looking at the origin, expressed as
            a rotation of the model around it (in degrees) plus a distance from
            it. A successful load and the reset key restore these defaults. */
        Float _azimuth = 35.0f;
        Float _elevation = 20.0f;
        Float _distance = 3.0f;
};

ModelViewer::ModelViewer(const Arguments& arguments):
    Platform::Application{arguments,
        /* Window properties and GL context properties are passed separately,
           as they describe two different things. Resizable is what gives the
           window a maximize button and drag handles -- without it SDL creates a
           fixed-size window and the maximize button is disabled. */
        Configuration{}.setTitle("Simple 3D Model Viewer").setSize({1280, 720})
            .setWindowFlags(Configuration::WindowFlag::Resizable),
        /* 4x MSAA to smooth the silhouette of low-poly meshes */
        GLConfiguration{}.setSampleCount(4)}
{
    /* Without a depth test the triangles would be drawn in file order, with
       the ones further away sometimes covering the closer ones */
    GL::Renderer::enable(GL::Renderer::Feature::DepthTest);
    GL::Renderer::setClearColor(Color4{0.11f, 0.12f, 0.14f, 1.0f});

    /* Two lights. Their positions are in the same space as the transformed
       vertices handed to the shader (view space), where the model sits at the
       origin -- so this is a key light above/front-right plus a dimmer, cooler
       fill light from the opposite side. The number of lights has to match the
       count passed to the shader constructor above.

       The rest is a fixed material. The shader is constructed with an empty flag
       set (no AmbientTexture/DiffuseTexture/SpecularTexture), so no texture is
       ever sampled -- a mesh with UVs is still drawn with this flat color. */
    _shader.setLightPositions({Vector3{4.0f, 5.0f, 7.0f}, Vector3{-6.0f, -2.0f, 4.0f}})
        .setLightColors({Color4{1.0f, 0.98f, 0.94f, 1.0f}, Color4{0.35f, 0.4f, 0.5f, 1.0f}})
        .setAmbientColor(Color4{0.14f, 0.14f, 0.16f, 1.0f})
        .setDiffuseColor(Color4{0.85f, 0.78f, 0.70f, 1.0f})
        .setSpecularColor(Color4{0.5f, 0.5f, 0.5f, 1.0f})
        .setShininess(60.0f);

    /* The model file can be passed as the first command-line argument; it
       defaults to model.obj in the current working directory. Magnum parses and
       removes its own --magnum-* options in the Application constructor and
       compacts argc/argv, so anything left that doesn't look like an option is
       the model path. */
    std::string filename = "model.obj";
    for(int i = 1; i != arguments.argc; ++i) {
        const std::string argument = arguments.argv[i];
        if(!argument.empty() && argument[0] != '-') {
            filename = argument;
            break;
        }
    }

    /* A missing or broken model is not fatal: the window stays open so a file
       can be dropped into it */
    if(!loadModel(filename))
        Debug{} << "Drag an .obj file into the window to load it";

    redraw();
}

bool ModelViewer::loadModel(const std::string& filename) {
    /* Failures are reported through @p error instead of exceptions so that a
       bad file can be rejected without touching the currently shown model */
    std::string error;
    Containers::Optional<Trade::MeshData> meshData = ObjLoader::loadObj(filename, error);
    if(!meshData) {
        Debug{} << error.c_str();
        return false;
    }

    /* Bounding box, used to center the model and to fit it into a unit sphere
       regardless of the units it was exported in. The loader refuses files
       without faces, so the mesh is guaranteed non-empty and positions[0] is a
       valid initial value. */
    const Containers::StridedArrayView1D<const Vector3> positions =
        meshData->attribute<Vector3>(Trade::MeshAttribute::Position);
    Vector3 min = positions[0], max = positions[0];
    for(std::size_t i = 1; i != positions.size(); ++i) {
        min = Math::min(min, positions[i]);
        max = Math::max(max, positions[i]);
    }
    /* scaling * translation, applied as scale(translate(p)): the bounding box
       center first moves to the origin, then half of the box diagonal is scaled
       to 1. A sphere around the box has exactly that radius, so the model fits
       into a unit sphere no matter how it's oriented. The 1/radius guard keeps
       degenerate (zero-size) models from producing an infinite scale. */
    const Vector3 center = (min + max)*0.5f;
    const Float radius = (max - min).length()*0.5f;
    const Matrix4 model = Matrix4::scaling(Vector3{radius > 0.0f ? 1.0f/radius : 1.0f})*
        Matrix4::translation(-center);

    /* Upload to the GPU; compile() creates the vertex/index buffers and binds
       each attribute to the location the Phong shader declares for it (Magnum's
       fixed convention: Position = 0, TextureCoordinates = 1, Normal = 5). A
       local instance is used so that a failure here leaves the old model
       intact. */
    GL::Mesh mesh = MeshTools::compile(*meshData);

    /* Report the index count, not a triangle count (3 indices per triangle) */
    Debug{} << "Loaded" << filename.c_str() << "with" << positions.size() << "vertices and"
            << meshData->indexCount() << "indices, UVs:"
            << (meshData->hasAttribute(Trade::MeshAttribute::TextureCoordinates) ? "yes" : "no");

    /* Only replace the previous model once everything succeeded -- that's what
       makes a failed drag & drop a no-op instead of clearing the view */
    _mesh = std::move(mesh);
    _model = model;
    /* Keep the CPU-side data around so e.g. the UV attribute is still readable
       after this function returns; it also doubles as the "is a model loaded"
       flag used by drawEvent() */
    _meshData = std::move(meshData);

    /* Frame the new model with the default camera */
    _azimuth = 35.0f;
    _elevation = 20.0f;
    _distance = 3.0f;

    /* The title takes UTF-8, which is also what SDL gives us for dropped files */
    setWindowTitle("Simple 3D Model Viewer - " + filename);
    redraw();
    return true;
}

void ModelViewer::anyEvent(SDL_Event& event) {
    if(event.type != SDL_DROPFILE) return;

    /* SDL allocates the path string and expects the receiver to free it. Each
       dropped file arrives as its own event, so multi-file drops load the last
       one. */
    Debug{} << "Dropped file:" << event.drop.file;
    loadModel(event.drop.file);
    SDL_free(event.drop.file);
}

void ModelViewer::drawEvent() {
    GL::defaultFramebuffer.clear(GL::FramebufferClear::Color | GL::FramebufferClear::Depth);

    /* No model loaded yet: keep clearing so the window doesn't show stale
       contents while it idles. A failed load of a new file keeps the previous
       model, so this is only true before the first successful load. A zero-height
       framebuffer (minimized window) is skipped as well, otherwise the aspect
       ratio below would divide by zero. */
    if(_meshData && _viewport.y() > 0) {
        const Float aspectRatio = Vector2{_viewport}.aspectRatio();

        /* Magnum's perspectiveProjection() expects the *horizontal* field of
           view. A viewer wants a fixed *vertical* one instead: maximizing or
           widening the window then keeps the model the same size and reveals
           more to the sides, instead of cropping it top and bottom.
           tan(h/2) = tan(v/2) * aspect, with the vertical FOV chosen so that
           the default 16:9 window is framed exactly like the original fixed
           45°-horizontal view. The near/far planes only have to cover the camera
           distance range plus the unit-sized model, not arbitrary scene
           extents. */
        const Float tanHalfVerticalFov = Math::tan(Deg{22.5f})*720.0f/1280.0f;
        const Matrix4 projection = Matrix4::perspectiveProjection(
            Rad{2.0f*Math::atan(tanHalfVerticalFov*aspectRatio)},
            aspectRatio, 0.05f, 100.0f);
        /* Camera sitting on +Z and looking at the origin: rotate the model
           first (azimuth around Y, then elevation around X), then push it away
           from the camera. Increasing the azimuth spins the model to the right,
           which is what a rightward drag should do. */
        const Matrix4 view = Matrix4::translation(Vector3::zAxis(-_distance))*
            Matrix4::rotationX(Deg{_elevation})*Matrix4::rotationY(Deg{_azimuth});
        /* view * model is also the space the light positions were set in */
        const Matrix4 transformation = view*_model;

        _shader.setProjectionMatrix(projection)
            .setTransformationMatrix(transformation)
            /* The model is scaled uniformly, so the rotation/scaling part can be
               used as a normal matrix directly */
            .setNormalMatrix(transformation.rotationScaling())
            .draw(_mesh);
    }

    /* Rendering goes to the back buffer, Magnum doesn't present it implicitly */
    swapBuffers();
}

void ModelViewer::viewportEvent(ViewportEvent& event) {
    /* Framebuffer size, not window size -- on HiDPI displays the framebuffer is
       in pixels and therefore larger than the window (which is in window units) */
    GL::defaultFramebuffer.setViewport({{}, event.framebufferSize()});

    _viewport = event.framebufferSize();
    redraw();
}

void ModelViewer::keyPressEvent(KeyEvent& event) {
    if(event.key() == KeyEvent::Key::Esc) {
        exit(0);
    } else if(event.key() == KeyEvent::Key::R) {
        /* Must stay in sync with the defaults in loadModel() */
        _azimuth = 35.0f;
        _elevation = 20.0f;
        _distance = 3.0f;
        redraw();
    } else {
        /* Not our key -- leave the event unaccepted for anything else that
           might be listening */
        return;
    }

    event.setAccepted();
}

void ModelViewer::mouseMoveEvent(MouseMoveEvent& event) {
    /* Only orbit while the left button is held, so merely moving the mouse over
       the window doesn't spin the model */
    if(!(event.buttons() & MouseMoveEvent::Button::Left)) return;

    /* relativePosition() is in pixels, so this is 0.5° per pixel. Elevation is
       clamped to ±89° so dragging past the top/bottom stops there instead of
       continuing into an upside-down view. */
    const Vector2 delta = Vector2{event.relativePosition()};
    _azimuth += delta.x()*0.5f;
    _elevation = Math::clamp(_elevation + delta.y()*0.5f, -89.0f, 89.0f);

    redraw();
    event.setAccepted();
}

void ModelViewer::mouseScrollEvent(MouseScrollEvent& event) {
    if(!event.offset().y()) return;

    /* Multiplicative zoom, so one wheel notch always changes the distance by
       the same fraction instead of a fixed step. Clamped to keep the model in
       a usable size range. */
    _distance = Math::clamp(_distance*(1.0f - event.offset().y()*0.1f), 0.6f, 30.0f);

    redraw();
    event.setAccepted();
}

}  // namespace

/* Generates main(): constructs the application with the process arguments and
   runs the event loop */
MAGNUM_SDL2APPLICATION_MAIN(ModelViewer)
