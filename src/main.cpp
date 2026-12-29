/*
    Simple 3D model viewer -- displays a single .obj or .fbx file in a window.

    Navigation follows Blender's default keymap:
        middle mouse button drag     orbit
        shift + middle mouse button  pan
        ctrl + middle mouse button   zoom
        mouse wheel                  zoom

    Plus, viewer-specific:
        drop an .obj/.fbx file       load / replace the model
        numpad . / Home              frame the model (a load does this too)
        Esc                          quit
*/

#include "FbxLoader.h"
#include "Mesh.h"
#include "ObjLoader.h"
#include "PhongShader.h"
#include "WindowIconData.h"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <Corrade/Containers/ArrayView.h>
#include <Corrade/Utility/Debug.h>

#include <Magnum/GL/Attribute.h>
#include <Magnum/GL/Buffer.h>
#include <Magnum/GL/DefaultFramebuffer.h>
#include <Magnum/GL/Mesh.h>
#include <Magnum/GL/Renderer.h>
#include <Magnum/Math/Color.h>
#include <Magnum/Math/Functions.h>
#include <Magnum/Math/Matrix3.h>
#include <Magnum/Math/Matrix4.h>
#include <Magnum/Math/Range.h>
#include <Magnum/Math/Vector2.h>
#include <Magnum/Platform/Sdl2Application.h>

/* Has to come after Magnum/Platform/Sdl2Application.h, which defines
   SDL_MAIN_HANDLED so SDL doesn't rename our main() to SDL_main() */
#include <SDL2/SDL.h>

using namespace Magnum;

namespace {

/* Camera tuning, matching Blender's feel */

/** Degrees of orbit per pixel of middle-button drag. Blender's turntable orbit
    turns roughly once per window width, which is ~0.3°/px at 1280 px. */
constexpr Float OrbitDegreesPerPixel = 0.3f;

/** Zoom factor per mouse wheel notch, matching Blender's 1.2x per step */
constexpr Float WheelZoomStep = 1.2f;

/** Zoom factor per pixel of a Ctrl+middle-button drag */
constexpr Float DragZoomStep = 1.01f;

/** Closest and farthest the camera may get to the point it orbits */
constexpr Float MinDistance = 0.1f;
constexpr Float MaxDistance = 100.0f;

/** How much further back than a perfect fit the camera is placed when framing
    a model, i.e. how much empty space is left around it. 1.1 keeps the tight
    axis of the model at roughly 90% of the view. */
constexpr Float FrameMargin = 1.1f;

/** Window title while no model is loaded, and the start of it otherwise */
constexpr const char* WindowTitle = "Simple 3D Model Viewer";

/** @brief Lowercase extension of @p filename, including the dot
 *
 * Returns an empty string if the file name has no extension. Dots in directory
 * names are ignored.
 */
std::string lowercaseExtension(const std::string& filename) {
    const std::size_t slash = filename.find_last_of("/\\");
    const std::size_t dot = filename.find_last_of('.');
    if(dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};

    std::string extension = filename.substr(dot);
    for(char& c: extension)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return extension;
}

/** Tangent of half of the fixed vertical field of view used by the projection.
    Magnum takes a horizontal FOV, so drawEvent() derives it from this; the pan
    code needs it too to convert pixels into world units. */
Float tanHalfVerticalFov() {
    return Math::tan(Deg{22.5f})*720.0f/1280.0f;
}

/**
 * @brief Sets the icon of the window
 *
 * Covers the title bar, Alt+Tab and the taskbar entry of the running app. The
 * icon Explorer shows for the executable itself is a separate thing: that one
 * is a Windows resource compiled into the binary, see resources/viewer.rc.
 *
 * Magnum 2020.06's Sdl2Application::setWindowIcon() flips the image into a view
 * with a negative stride and passes that to
 * SDL_CreateRGBSurfaceWithFormatFrom(), which SDL 2.30 and newer reject as an
 * invalid pitch -- the icon then silently never reaches the window. Building
 * the surface here from the same pixels with a regular, positive stride does
 * the same job on any SDL version.
 */
void applyWindowIcon(SDL_Window* window) {
    /* SDL_PIXELFORMAT_ABGR8888 is RGBA in memory on little-endian machines,
       i.e. exactly the byte order WindowIconData holds */
    SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<unsigned char*>(WindowIconData::Pixels),
        WindowIconData::Size, WindowIconData::Size, 32, WindowIconData::Size*4,
        SDL_PIXELFORMAT_ABGR8888);
    if(!icon) {
        Warning{} << "cannot create the window icon:" << SDL_GetError();
        return;
    }

    /* SDL_SetWindowIcon() copies the pixels, so the surface can go right away */
    SDL_SetWindowIcon(window, icon);
    SDL_FreeSurface(icon);
}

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
        /** What a middle-button drag is currently doing. Like Blender, the mode
            is picked when the button goes down and kept until it's released, so
            pressing Shift mid-drag doesn't turn an orbit into a pan. */
        enum class DragMode: UnsignedByte { None, Orbit, Pan, Zoom };

        void drawEvent() override;
        void viewportEvent(ViewportEvent& event) override;
        void keyPressEvent(KeyEvent& event) override;
        void mousePressEvent(MouseEvent& event) override;
        void mouseReleaseEvent(MouseEvent& event) override;
        void mouseMoveEvent(MouseMoveEvent& event) override;
        void mouseScrollEvent(MouseScrollEvent& event) override;
        /* Magnum 2020.06 has no drop event, so raw SDL events are handled here.
           This is called only for events that Magnum's own callbacks above
           didn't consume; it's a private virtual in the base class, which is
           fine to override (access control doesn't apply to overrides). */
        void anyEvent(SDL_Event& event) override;

        /** Tell the user about a problem. The viewer has no console, so this is
            the only place where they would see it. */
        void showError(const std::string& message);

        /** Load @p filename, replacing the current model; returns @cpp false @ce
            if the file couldn't be loaded, in which case nothing is changed */
        bool loadModel(const std::string& filename);

        /** Move the camera so that the current model fills the view, seen from
            the current angle and leaving @ref FrameMargin of empty space around
            it. Does nothing if no model is loaded or the window has no area. */
        void frameModel();

        /* The GL objects are created empty, as they are constructed before the
           constructor below had a chance to create the GL context */
        GL::Mesh _mesh{NoCreate};

        /** CPU-side copy of the loaded mesh, so positions, normals and
            texture coordinates stay accessible (the GL::Mesh above lives only
            on the GPU) */
        std::optional<Mesh> _meshData;

        /** Blinn-Phong shader with two light sources, see PhongShader.h */
        Render::PhongShader _shader{NoCreate};

        /** Transformation centering the model at origin and scaling it into a
            unit-radius sphere */
        Matrix4 _model{Math::IdentityInit};

        /** Bounding box of the model after @ref _model is applied, i.e. in the
            space the camera lives in. @ref _model centres the model on the
            origin, so the centre of this box is always 0; framing only needs
            its extents. */
        Range3D _modelBounds;

        /** Size of the framebuffer, for the projection aspect ratio. Updated in
            viewportEvent(); initialized to the requested window size so the
            very first frame is correct even if no event arrived yet. */
        Vector2i _viewport{1280, 720};

        /** Camera: a point on the +Z axis looking at @ref _target, rotated
            around it by azimuth (Y) and elevation (X) in degrees, and pushed
            back from it by the distance. Loading a model resets the angles and
            then frames it, see @ref frameModel(). */
        Float _azimuth = 35.0f;
        Float _elevation = 20.0f;
        Float _distance = 3.0f;

        /** Point the camera orbits around and looks at, in the same space as
            the model after @ref _model is applied (the model sits at the
            origin). Shift+drag moves it, so panning then orbiting keeps the new
            point centered. */
        Vector3 _target{0.0f};

        /** Middle-button drag in progress, if any */
        DragMode _dragMode = DragMode::None;
};

ModelViewer::ModelViewer(const Arguments& arguments):
    Platform::Application{arguments, NoCreate}
{
    /* Window properties and GL context properties are passed separately, as they
       describe two different things. Resizable is what gives the window a
       maximize button and drag handles -- without it SDL creates a fixed-size
       window and the maximize button is disabled. */
    Configuration configuration;
    configuration.setTitle(WindowTitle).setSize({1280, 720})
        .setWindowFlags(Configuration::WindowFlag::Resizable);
    /* 4x MSAA to smooth the silhouette of low-poly meshes; it's only a nicety,
       so go without it if the driver refuses. If that fails as well there's no
       usable OpenGL, and without a message the viewer would just never appear. */
    if(!tryCreate(configuration, GLConfiguration{}.setSampleCount(4)) &&
       !tryCreate(configuration)) {
        showError("Cannot create an OpenGL 3.3 window. Updating the graphics driver may help.");
        std::exit(1);
    }

    _shader = Render::PhongShader{};

    /* Title bar, Alt+Tab and taskbar icon; the icon that Explorer shows for the
       .exe itself can't be set from code, that one is a Windows resource, see
       resources/viewer.rc. */
    applyWindowIcon(window());

    /* Without a depth test the triangles would be drawn in file order, with
       the ones further away sometimes covering the closer ones */
    GL::Renderer::enable(GL::Renderer::Feature::DepthTest);
    /* 50% grey. The window isn't an sRGB-encoded surface, so the value reaches
       the framebuffer as-is and comes out as 128/128/128 -- neutral enough that
       neither the lit nor the shadowed side of a model disappears into it */
    GL::Renderer::setClearColor(Color4{0.5f, 0.5f, 0.5f, 1.0f});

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

    /* The model file can be passed as the first command-line argument. Magnum
       parses and removes its own --magnum-* options in the Application
       constructor and compacts argc/argv, so anything left that doesn't look
       like an option is the model path. */
    std::string filename;
    for(int i = 1; i != arguments.argc; ++i) {
        const std::string argument = arguments.argv[i];
        if(!argument.empty() && argument[0] != '-') {
            filename = argument;
            break;
        }
    }

    /* Without one, show the sample model when started from the project root. It
       isn't there on anyone else's machine, which is nothing to complain about. */
    const char* const sample = "test_geometry/model.obj";
    std::error_code errorCode;
    if(filename.empty() && std::filesystem::exists(sample, errorCode)) filename = sample;

    /* A missing or broken model is not fatal: the window stays open so a file
       can be dropped into it */
    if(filename.empty() || !loadModel(filename))
        setWindowTitle(std::string{WindowTitle} + " - drop an OBJ or FBX file here");

    redraw();
}

void ModelViewer::showError(const std::string& message) {
    Error{} << message.c_str();
    /* There may be no window yet, in which case the box has no parent */
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, WindowTitle, message.c_str(), window());
}

bool ModelViewer::loadModel(const std::string& filename) {
    /* Failures are reported through @p error instead of exceptions so that a
       bad file can be rejected without touching the currently shown model */
    std::string error;
    /* Pick the loader by extension; anything that isn't .fbx goes through the
       OBJ loader, so extensionless files keep working as before */
    /* The OBJ loader repairs instead of refusing a file; keep what it had to
       drop so a partial model doesn't look like a complete one */
    ObjLoader::LoadStats objStats;
    std::optional<Mesh> meshData =
        lowercaseExtension(filename) == ".fbx" ?
            FbxLoader::loadFbx(filename, error) : ObjLoader::loadObj(filename, error, &objStats);
    if(!meshData) {
        showError(error);
        return false;
    }

    /* Bounding box, used to center the model and to fit it into a unit sphere
       regardless of the units it was exported in. The loader refuses files
       without faces, so the mesh is guaranteed non-empty and positions[0] is a
       valid initial value. */
    const std::vector<Vec3>& meshPositions = meshData->positions;
    const Containers::ArrayView<const Vector3> positions{
        reinterpret_cast<const Vector3*>(meshPositions.data()), meshPositions.size()};
    Vector3 min = positions[0], max = positions[0];
    for(std::size_t i = 1; i != positions.size(); ++i) {
        min = Math::min(min, positions[i]);
        max = Math::max(max, positions[i]);
    }
    /* A single NaN or infinite coordinate poisons min/max and, through them, the
       whole transform -- the model then disappears without a word. Rebuild the
       box from the finite positions in that case; the check costs nothing on
       files that are fine, which is all of them in practice. */
    auto isFinite = [](const Vector3& v) {
        return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
    };
    Vector3 center = (min + max)*0.5f;
    Float radius = (max - min).length()*0.5f;
    if(!isFinite(center) || !std::isfinite(radius)) {
        bool found = false;
        for(std::size_t i = 0; i != positions.size(); ++i) {
            if(!isFinite(positions[i])) continue;
            min = found ? Vector3{Math::min(min, positions[i])} : positions[i];
            max = found ? Vector3{Math::max(max, positions[i])} : positions[i];
            found = true;
        }
        center = found ? Vector3{(min + max)*0.5f} : Vector3{0.0f};
        radius = found ? (max - min).length()*0.5f : 0.0f;
    }

    /* scaling * translation, applied as scale(translate(p)): the bounding box
       center first moves to the origin, then half of the box diagonal is scaled
       to 1. A sphere around the box has exactly that radius, so the model fits
       into a unit sphere no matter how it's oriented. The 1/radius guard keeps
       degenerate (zero-size) models from producing an infinite scale. */
    const Matrix4 model = Matrix4::scaling(Vector3{radius > 0.0f ? 1.0f/radius : 1.0f})*
        Matrix4::translation(-center);

    /* Upload to the GPU, binding the attributes to the locations declared in
       PhongShader.cpp. UVs stay on the CPU as no shader reads them yet. A local
       instance is used so that a failure here leaves the old model intact. */
    const auto upload = [](GL::Buffer::TargetHint target, const auto& data) {
        GL::Buffer buffer{target};
        /* The view converts the element count to bytes by itself */
        buffer.setData(Containers::ArrayView<const void>{data.data(), data.size()},
            GL::BufferUsage::StaticDraw);
        return buffer;
    };
    GL::Mesh mesh;
    mesh.setCount(Int(meshData->indices.size()))
        .addVertexBuffer(upload(GL::Buffer::TargetHint::Array, meshData->positions),
            0, GL::Attribute<0, Vector3>{})
        .addVertexBuffer(upload(GL::Buffer::TargetHint::Array, meshData->normals),
            0, GL::Attribute<5, Vector3>{})
        .setIndexBuffer(upload(GL::Buffer::TargetHint::ElementArray, meshData->indices),
            0, GL::MeshIndexType::UnsignedInt);

    /* Report the index count, not a triangle count (3 indices per triangle) */
    Debug{} << "Loaded" << filename.c_str() << "with" << positions.size() << "vertices and"
            << meshData->indices.size() << "indices, UVs:"
            << (meshData->textureCoordinates.empty() ? "no" : "yes");

    /* The title takes UTF-8, which is also what SDL gives us for dropped files */
    std::string title = std::string{WindowTitle} + " - " + filename;
    /* The loader repairs instead of refusing a file, so say what it had to drop
       -- a partial model shouldn't look like a complete one */
    if(objStats.invalidFaces)
        title += " (" + std::to_string(objStats.invalidFaces) + " broken faces skipped)";

    /* Only replace the previous model once everything succeeded -- that's what
       makes a failed drag & drop a no-op instead of clearing the view */
    _mesh = std::move(mesh);
    _model = model;
    /* The box that transform was derived from, now in world space; it is a
       translation and a uniform scale, so transforming the two corners is
       enough. frameModel() below needs it. */
    _modelBounds = Range3D{_model.transformPoint(min), _model.transformPoint(max)};
    /* Keep the CPU-side data around so e.g. the UV attribute is still readable
       after this function returns; it also doubles as the "is a model loaded"
       flag used by drawEvent() */
    _meshData = std::move(meshData);

    /* Start from the default angle, then fit the model instead of using a fixed
       distance: a cube fills its unit sphere differently from a flat slab, and
       models come in every shape */
    _azimuth = 35.0f;
    _elevation = 20.0f;
    frameModel();

    setWindowTitle(title);
    redraw();
    return true;
}

void ModelViewer::frameModel() {
    /* Nothing to frame before the first successful load, and no usable aspect
       ratio while the window is minimised */
    if(!_meshData || _viewport.y() <= 0) return;

    /* The same rotation drawEvent() builds, without the translation. With the
       camera on +Z at distance d a corner lands in view space at
       rotation*corner + (0, 0, -d), so it is seen at depth d - z and is inside
       the frustum once |x| <= (d - z)*tan(half horizontal FOV), and the same
       for y. Rearranged, that corner requires d >= z + |x|/tan(half horizontal
       FOV); the largest of the eight requirements fits the whole box. */
    const Matrix3 rotation = (Matrix4::rotationX(Deg{_elevation})*
        Matrix4::rotationY(Deg{_azimuth})).rotationScaling();
    const Float tanVertical = tanHalfVerticalFov();
    const Float tanHorizontal = tanVertical*Vector2{_viewport}.aspectRatio();
    const Vector3 center = _modelBounds.center();
    const Vector3 half = _modelBounds.size()*0.5f;

    Float distance = 0.0f;
    for(UnsignedInt i = 0; i != 8; ++i) {
        /* One of the box corners, relative to the centre, in camera space --
           which is all the requirement above needs, so the centre is not added
           back */
        const Vector3 corner = rotation*Vector3{
            (i & 1 ? half.x() : -half.x()),
            (i & 2 ? half.y() : -half.y()),
            (i & 4 ? half.z() : -half.z())};
        distance = Math::max(distance, corner.z() + Math::abs(corner.x())/tanHorizontal);
        distance = Math::max(distance, corner.z() + Math::abs(corner.y())/tanVertical);
    }

    /* A box with no size at all (a model of a single point) needs no distance;
       keep the fixed one rather than clamping to the nearest limit */
    _distance = Math::clamp(distance > 0.0f ? distance*FrameMargin : 3.0f,
        MinDistance, MaxDistance);
    _target = center;
    redraw();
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
        const Float tanHalfFov = tanHalfVerticalFov();
        const Matrix4 projection = Matrix4::perspectiveProjection(
            Rad{2.0f*Math::atan(tanHalfFov*aspectRatio)},
            aspectRatio, 0.05f, 100.0f);
        /* Camera sitting on +Z, looking at the orbit target: shift the world by
           the pan offset first, rotate it (azimuth around Y, then elevation
           around X), then push it away from the camera. Increasing the azimuth
           spins the model to the right, which is what a rightward MMB drag
           should do. */
        const Matrix4 view = Matrix4::translation(Vector3::zAxis(-_distance))*
            Matrix4::rotationX(Deg{_elevation})*Matrix4::rotationY(Deg{_azimuth})*
            Matrix4::translation(-_target);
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
    /* Blender's Frame Selected and Frame All; there is no selection here, so
       both fit the whole model. Numpad period reaches us as SDLK_KP_PERIOD,
       which Magnum's Key enum has no name for -- its NumDecimal is the decimal
       separator key that only some layouts have -- hence the cast. With Num
       Lock off the same key arrives as SDLK_DELETE, which is left alone, as
       Blender does too. */
    if(event.key() == KeyEvent::Key::Home ||
       event.key() == KeyEvent::Key::NumDecimal ||
       event.key() == static_cast<KeyEvent::Key>(SDLK_KP_PERIOD)) {
        frameModel();
    } else if(event.key() == KeyEvent::Key::Esc) {
        exit(0);
    } else {
        /* Not our key -- leave the event unaccepted for anything else that
           might be listening */
        return;
    }

    event.setAccepted();
}

void ModelViewer::mousePressEvent(MouseEvent& event) {
    /* Only the middle button navigates, and only it starts a drag. The modifier
       pressed at this moment decides what the drag will do for its whole
       duration. */
    if(event.button() != MouseEvent::Button::Middle) return;

    const InputEvent::Modifiers modifiers = event.modifiers();
    if(modifiers & InputEvent::Modifier::Shift)
        _dragMode = DragMode::Pan;
    else if(modifiers & InputEvent::Modifier::Ctrl)
        _dragMode = DragMode::Zoom;
    else
        _dragMode = DragMode::Orbit;

    event.setAccepted();
}

void ModelViewer::mouseReleaseEvent(MouseEvent& event) {
    if(event.button() != MouseEvent::Button::Middle) return;

    _dragMode = DragMode::None;
    event.setAccepted();
}

void ModelViewer::mouseMoveEvent(MouseMoveEvent& event) {
    if(_dragMode == DragMode::None) return;

    /* Defensive: if the button was released outside the window, the release
       event never reached us -- stop dragging instead of navigating forever */
    if(!(event.buttons() & MouseMoveEvent::Button::Middle)) {
        _dragMode = DragMode::None;
        return;
    }

    const Vector2 delta = Vector2{event.relativePosition()};
    switch(_dragMode) {
        case DragMode::Orbit:
            /* Elevation is clamped just short of the poles so dragging past the
               top/bottom stops there instead of continuing into an upside-down
               view */
            _azimuth += delta.x()*OrbitDegreesPerPixel;
            _elevation = Math::clamp(_elevation + delta.y()*OrbitDegreesPerPixel, -89.0f, 89.0f);
            break;

        case DragMode::Pan: {
            /* Move the orbit target so the model follows the cursor 1:1. Pixels
               are converted to world units at the target's depth, then rotated
               from camera space to world space with the inverse (transpose) of
               the camera rotation. */
            const Matrix3 rotation = (Matrix4::rotationX(Deg{_elevation})*
                Matrix4::rotationY(Deg{_azimuth})).rotationScaling();
            const Float worldUnitsPerPixel = 2.0f*_distance*tanHalfVerticalFov()/_viewport.y();
            const Vector3 right = rotation.transposed()*Vector3::xAxis();
            const Vector3 up = rotation.transposed()*Vector3::yAxis();
            _target += (right*(-delta.x()) + up*delta.y())*worldUnitsPerPixel;
        } break;

        case DragMode::Zoom:
            /* Dragging up (negative y) zooms in */
            _distance = Math::clamp(_distance*std::pow(DragZoomStep, delta.y()),
                MinDistance, MaxDistance);
            break;

        case DragMode::None:
            break; /* handled above */
    }

    redraw();
    event.setAccepted();
}

void ModelViewer::mouseScrollEvent(MouseScrollEvent& event) {
    if(!event.offset().y()) return;

    /* One notch is a 1.2x step, like Blender; scrolling up (positive y) zooms
       in. Exponential so fractional or multi-notch deltas behave sensibly. */
    _distance = Math::clamp(_distance*std::pow(WheelZoomStep, -event.offset().y()),
        MinDistance, MaxDistance);

    redraw();
    event.setAccepted();
}

}  // namespace

/* Generates main(): constructs the application with the process arguments and
   runs the event loop */
MAGNUM_SDL2APPLICATION_MAIN(ModelViewer)
