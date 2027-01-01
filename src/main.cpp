/*
    Simple 3D model viewer -- displays a single model file in a window.

    Navigation follows Blender's default keymap, where the left button does the
    same as the middle one:
        middle mouse button drag     orbit
        shift + middle mouse button  pan
        ctrl + middle mouse button   zoom
        mouse wheel                  zoom

    Plus, viewer-specific:
        right mouse button drag      pan
        drop a model file, Ctrl+O    load / replace the model
        left / right arrow           previous / next model in the folder
        U                            switch between Y and Z pointing up
        numpad . / Home              frame the model (a load does this too)
        F1                           show the controls, then the licences
        F2                           add to or remove from "Open with"
        Esc                          quit
*/

#include "Dialogs.h"
#include "HelpText.h"
#include "Matrix.h"
#include "Mesh.h"
#include "ModelFolder.h"
#include "ModelLoader.h"
#include "OpenWith.h"
#include "PhongShader.h"
#include "TextOverlay.h"
#include "WindowIconData.h"

/* Declares all of OpenGL, so GLFW must not */
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

/* Camera tuning, matching Blender's feel */

/** Degrees of orbit per pixel of a drag. Blender's turntable orbit
    turns roughly once per window width, which is ~0.3°/px at 1280 px. */
constexpr float OrbitDegreesPerPixel = 0.3f;

/** Zoom factor per mouse wheel notch, matching Blender's 1.2x per step */
constexpr float WheelZoomStep = 1.2f;

/** Zoom factor per pixel of a Ctrl+drag */
constexpr float DragZoomStep = 1.01f;

/** Closest and farthest the camera may get to the point it orbits */
constexpr float MinDistance = 0.1f;
constexpr float MaxDistance = 100.0f;

/** How much further back than a perfect fit the camera is placed when framing
    a model, i.e. how much empty space is left around it. 1.1 keeps the tight
    axis of the model at roughly 90% of the view. */
constexpr float FrameMargin = 1.1f;

/** Tangent of half of the vertical field of view. It is fixed, so making the
    window wider keeps the model the same size and reveals more to the sides. In
    a 16:9 window it amounts to 45° horizontally: tan(45°/2)*9/16. */
constexpr float TanHalfFov = 0.41421356f*9.0f/16.0f;

/** Height of the on-screen text in pixels */
constexpr float TextSize = 18.0f;

/** Seconds until a load is worth mentioning. Most are over before that, and text
    that flashes up is only distracting. */
constexpr double LoadingTextDelay = 0.3;

/** Window title while no model is loaded, and the start of it otherwise */
constexpr const char* WindowTitle = "Simple 3D Model Viewer";

/** A model file being loaded by another thread */
struct Load {
    std::string filename;
    /** Position in the folder if the file was reached with the arrow keys, such as
        " (3 of 12)", otherwise empty */
    std::string position;
    std::thread thread;
    double startTime;
    /** Set by the thread at the very end, everything below is safe to read then */
    std::promise<void> finished;
    std::future<void> whenFinished = finished.get_future();

    /** Empty if it failed, in which case there's an error message */
    std::optional<Mesh> mesh;
    std::string error;
    std::uint32_t invalidFaces = 0;
    /** Bounding box */
    Vec3 min, max;
};

/** Load the file and calculate the bounding box, doesn't touch anything else */
void run(Load& load) {
    try {
        load.mesh = ModelLoader::loadModel(load.filename, load.error, load.invalidFaces);
    } catch(const std::bad_alloc&) {
        load.error = "Cannot load " + load.filename + ": there is not enough memory";
    }
    if(!load.mesh) return;

    /* Bounding box, used to center the model and to fit it into a unit sphere
       regardless of the units it was exported in. The loader refuses files
       without faces, so the mesh is guaranteed non-empty and positions[0] is a
       valid initial value. */
    Vec3 min = load.mesh->positions[0], max = min;
    for(const Vec3& position: load.mesh->positions) {
        min = ::min(min, position);
        max = ::max(max, position);
    }
    /* A single NaN or infinite coordinate poisons min/max and, through them, the
       whole transform -- the model then disappears without a word. Rebuild the
       box from the finite positions in that case; the check costs nothing on
       files that are fine, which is all of them in practice. */
    const auto isFinite = [](const Vec3& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if(!isFinite(min) || !isFinite(max)) {
        bool found = false;
        min = max = Vec3{};
        for(const Vec3& position: load.mesh->positions) {
            if(!isFinite(position)) continue;
            min = found ? ::min(min, position) : position;
            max = found ? ::max(max, position) : position;
            found = true;
        }
    }

    load.min = min;
    load.max = max;
}

/**
 * @brief The viewer behind the window
 *
 * Draws a single Phong-shaded mesh. The model is centered at the origin and
 * scaled into a unit sphere when loaded, so one fixed camera setup works for
 * any model regardless of its original units or position.
 */
class ModelViewer {
    public:
        /** Take over a window with a current OpenGL context: handle its input
            and set up everything needed for drawing. Returns @cpp false @ce if
            the driver isn't capable of it. */
        bool create(GLFWwindow* window);

        /** Start loading @p filename. It replaces the current model once that is
            done, or the user gets to see an error and nothing changes. With a
            @p position, see @ref Load::position, the camera stays where it is and
            an error is shown in place of the model. */
        void startLoading(const std::string& filename, const std::string& position = {});

        /** Wait for the file being loaded, but not longer than @p seconds. Returns
            whether it is finished. */
        bool waitForLoading(double seconds) const {
            return _load->whenFinished.wait_for(std::chrono::duration<double>{seconds}) ==
                std::future_status::ready;
        }

        /** Whether a file is being loaded */
        bool isLoading() const { return bool(_load); }

        /** Draw the model and show the result */
        void draw();

        /** Handle whatever happened since the last call, draw if anything changed
            and then sleep until something happens */
        void update();

    private:
        /** What a drag is currently doing. Like Blender, the mode
            is picked when the button goes down and kept until it's released, so
            pressing Shift mid-drag doesn't turn an orbit into a pan. */
        enum class DragMode { None, Orbit, Pan, Zoom };

        /** Take over the result of the load that just finished */
        void finishLoading();

        /** Load the next or previous model in the folder */
        void browse(bool forward);

        /** What to show on top of the model, null if nothing */
        const char* overlayText() const;

        void keyPressed(int key, int modifiers);
        void mouseButton(int button, int action, int modifiers);
        void mouseMoved(double x, double y);
        void mouseScrolled(double offset);

        /** Calculate @ref _model and the bounds after it from the bounds in the
            file */
        void updateTransform();

        /** Move the camera so that the current model fills the view, seen from
            the current angle and leaving @ref FrameMargin of empty space around
            it. Does nothing if no model is loaded or the window has no area. */
        void frameModel();

        /** Rotation of the camera around the point it looks at */
        Matrix cameraRotation() const { return rotationX(_elevation)*rotationY(_azimuth); }

        GLFWwindow* _window = nullptr;
        /** Window title for the current model */
        std::string _title = WindowTitle;
        bool _needsDraw = true;

        PhongShader _shader;
        TextOverlay _textOverlay;
        GLuint _vertexArray = 0;
        /** Positions, normals and indices of the model on the GPU */
        GLuint _buffers[3]{};

        /** File being loaded, if any, and the one to go on with after that */
        std::unique_ptr<Load> _load;
        std::string _nextFilename, _nextPosition;

        /** File that the arrow keys go on from */
        std::string _filename;
        /** Why there is no model, if the arrow keys reached a broken file */
        std::string _error;

        /** Page of the help that is open. The last two confirm what F2 did. */
        enum class Help { None, Controls, Licenses, OpenWithAdded, OpenWithRemoved } _help = Help::None;

        /** CPU-side copy of the loaded mesh, so positions, normals and
            texture coordinates stay accessible */
        std::optional<Mesh> _mesh;

        /** Bounding box of the model with the coordinates it has in the file */
        Vec3 _fileMin, _fileMax;

        /** Whether Z points up in the file instead of Y. Not every format says
            so, which is why it can be switched. */
        bool _zUp = false;
        /** Whether the user switched it, then the arrow keys keep it for the next model */
        bool _upSwitched = false;

        /** Transformation turning the model upright, centering it at origin and
            scaling it into a unit-radius sphere */
        Matrix _model;

        /** Half of the size of the model after @ref _model is applied, i.e. in
            the space the camera lives in. The center is always the origin. */
        Vec3 _halfSize;

        /** Size of the framebuffer in pixels */
        int _width = 0, _height = 0;

        /** Camera: a point on the +Z axis looking at @ref _target, rotated
            around it by azimuth (Y) and elevation (X) in degrees, and pushed
            back from it by the distance. Loading a model resets the angles and
            then frames it, see @ref frameModel(). */
        float _azimuth = 35.0f;
        float _elevation = 20.0f;
        float _distance = 3.0f;

        /** Point the camera orbits around and looks at, in the same space as
            the model after @ref _model is applied (the model sits at the
            origin). Shift+drag moves it, so panning then orbiting keeps the new
            point centered. */
        Vec3 _target;

        /** Drag in progress, if any, the button it belongs to, and where the
            mouse was */
        DragMode _dragMode = DragMode::None;
        int _dragButton = 0;
        double _mouseX = 0.0, _mouseY = 0.0;
};

/** The viewer that belongs to a window, for the callbacks below */
ModelViewer& viewer(GLFWwindow* window) {
    return *static_cast<ModelViewer*>(glfwGetWindowUserPointer(window));
}

/** The letter that a key has in the current keyboard layout. GLFW names keys by
    their position on a US keyboard, which is also what this falls back to for
    layouts without Latin letters. */
int letter(int key) {
    const char* const name = glfwGetKeyName(key, 0);
    return name && name[0] >= 'a' && name[0] <= 'z' && !name[1] ? name[0] - 'a' + 'A' : key;
}

bool ModelViewer::create(GLFWwindow* window) {
    _window = window;
    if(!_shader.create() || !_textOverlay.create()) return false;

    /* Without a depth test the triangles would be drawn in file order, with
       the ones further away sometimes covering the closer ones */
    glEnable(GL_DEPTH_TEST);
    /* 50% grey. The window isn't an sRGB-encoded surface, so the value reaches
       the framebuffer as-is and comes out as 128/128/128 -- neutral enough that
       neither the lit nor the shadowed side of a model disappears into it */
    glClearColor(0.5f, 0.5f, 0.5f, 1.0f);

    glfwSetWindowUserPointer(window, this);
    glfwGetFramebufferSize(window, &_width, &_height);
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow* window, int width, int height) {
        viewer(window)._width = width;
        viewer(window)._height = height;
        viewer(window)._needsDraw = true;
    });
    /* Windows doesn't return from its event handling while a window is being
       resized, so drawing has to happen from here */
    glfwSetWindowRefreshCallback(window, [](GLFWwindow* window) {
        viewer(window).draw();
    });
    glfwSetKeyCallback(window, [](GLFWwindow* window, int key, int, int action, int modifiers) {
        if(action == GLFW_PRESS) viewer(window).keyPressed(key, modifiers);
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* window, int button, int action, int modifiers) {
        viewer(window).mouseButton(button, action, modifiers);
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow* window, double x, double y) {
        viewer(window).mouseMoved(x, y);
    });
    glfwSetScrollCallback(window, [](GLFWwindow* window, double, double y) {
        viewer(window).mouseScrolled(y);
    });
    /* There is one model at a time, so of several files only the last counts */
    glfwSetDropCallback(window, [](GLFWwindow* window, int count, const char** paths) {
        if(count) viewer(window).startLoading(paths[count - 1]);
    });
    return true;
}

void ModelViewer::startLoading(const std::string& filename, const std::string& position) {
    /* A load can't be interrupted, so the new one has to wait for it. Loading both
       at the same time could take twice the memory. */
    if(_load) {
        _nextFilename = filename;
        _nextPosition = position;
        return;
    }

    _load = std::make_unique<Load>();
    _load->filename = filename;
    _load->position = position;
    _load->startTime = glfwGetTime();
    _load->thread = std::thread{[load = _load.get()] {
        run(*load);
        load->finished.set_value();
        /* Wakes up the main loop */
        glfwPostEmptyEvent();
    }};
    glfwSetWindowTitle(_window, (std::string{WindowTitle} + " - loading " + filename + position).c_str());
}

void ModelViewer::browse(bool forward) {
    /* Pressing the key again during a load goes on from the file that is next */
    const std::string& current = !_nextFilename.empty() ? _nextFilename :
        _load ? _load->filename : _filename;
    if(current.empty()) return;
    if(const std::optional<FolderEntry> next = findNextModel(current, forward)) {
        _help = Help::None;
        startLoading(next->filename, " (" + std::to_string(next->position) + " of " +
            std::to_string(next->count) + ")");
    }
}

void ModelViewer::finishLoading() {
    _load->thread.join();
    const std::unique_ptr<Load> load = std::move(_load);
    _needsDraw = true;

    /* The user has already moved on to another file */
    if(!_nextFilename.empty()) {
        startLoading(std::exchange(_nextFilename, {}), std::exchange(_nextPosition, {}));
        return;
    }

    const bool browsing = !load->position.empty();
    if(load->mesh || browsing || _filename.empty()) _filename = load->filename;
    if(load->mesh || browsing)
        _title = std::string{WindowTitle} + " - " + load->filename + load->position;

    /* A message box would be in the way of going on to the next file. The title has
       the name already, and the font doesn't have every character. */
    if(!load->mesh && browsing) {
        _mesh.reset();
        _error = load->error;
        const std::size_t name = _error.find(load->filename);
        if(name != std::string::npos)
            _error.replace(name, load->filename.size(), name == 0 ? "This file" : "this file");
        glfwSetWindowTitle(_window, _title.c_str());
        return;
    }

    /* A missing or broken file is not fatal, the previous model stays */
    if(!load->mesh) {
        glfwSetWindowTitle(_window, _title.c_str());
        draw();
        showErrorDialog(_window, WindowTitle, load->error);
        return;
    }
    std::optional<Mesh>& mesh = load->mesh;
    _error.clear();

    /* Upload to the GPU, in place of the previous model. UVs stay on the CPU as
       no shader reads them yet. */
    glDeleteVertexArrays(1, &_vertexArray);
    glDeleteBuffers(3, _buffers);
    glGenVertexArrays(1, &_vertexArray);
    glGenBuffers(3, _buffers);
    glBindVertexArray(_vertexArray);
    const auto upload = [](GLenum target, GLuint buffer, const auto& data) {
        glBindBuffer(target, buffer);
        glBufferData(target, GLsizeiptr(data.size()*sizeof(data[0])), data.data(), GL_STATIC_DRAW);
    };
    upload(GL_ARRAY_BUFFER, _buffers[0], mesh->positions);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    /* Without a buffer the attribute reads as zero, which the shader takes as
       flat shading, see Mesh::normals */
    if(!mesh->normals.empty()) {
        upload(GL_ARRAY_BUFFER, _buffers[1], mesh->normals);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    }
    if(!mesh->indices.empty())
        upload(GL_ELEMENT_ARRAY_BUFFER, _buffers[2], mesh->indices);

    std::printf("Loaded %s with %zu vertices and %zu triangles, UVs: %s\n",
        load->filename.c_str(), mesh->positions.size(), mesh->triangleCount(),
        mesh->textureCoordinates.empty() ? "no" : "yes");

    /* The loader repairs instead of refusing a file, so say what it had to drop
       -- a partial model shouldn't look like a complete one */
    if(load->invalidFaces)
        _title += " (" + std::to_string(load->invalidFaces) + " broken faces skipped)";
    glfwSetWindowTitle(_window, _title.c_str());

    _fileMin = load->min;
    _fileMax = load->max;
    if(!browsing) _upSwitched = false;
    if(!_upSwitched) _zUp = mesh->zUp;
    updateTransform();
    /* Keep the CPU-side data around so e.g. the UV attribute is still readable
       after this function returns; it also doubles as the "is a model loaded"
       flag used by draw() */
    _mesh = std::move(mesh);

    /* Start from the default angle, then fit the model instead of using a fixed
       distance: a cube fills its unit sphere differently from a flat slab, and
       models come in every shape. The arrow keys keep the angle, which makes it
       easy to compare models. */
    if(!browsing) {
        _azimuth = 35.0f;
        _elevation = 20.0f;
    }
    frameModel();
}

void ModelViewer::updateTransform() {
    const Vec3 center = (_fileMin + _fileMax)*0.5f;
    const Vec3 halfSize = (_fileMax - _fileMin)*0.5f;
    const float radius = length(halfSize);

    /* rotation * scaling * translation, applied from the right: the bounding box
       center first moves to the origin, then half of the box diagonal is scaled
       to 1. A sphere around the box has exactly that radius, so the model fits
       into a unit sphere no matter how it's oriented. The 1/radius guard keeps
       degenerate (zero-size) models from producing an infinite scale. */
    _model = (_zUp ? rotationX(-90.0f) : Matrix{})*
        scaling(radius > 0.0f && std::isfinite(1.0f/radius) ? 1.0f/radius : 1.0f)*
        translation(center*-1.0f);

    /* The rotation is by a right angle, so the box stays aligned to the axes.
       Its sides may swap places, though, hence the absolute value. */
    const Vec3 half = transformVector(_model, halfSize);
    _halfSize = {std::abs(half.x), std::abs(half.y), std::abs(half.z)};
}

void ModelViewer::frameModel() {
    /* Nothing to frame before the first successful load, and no usable aspect
       ratio while the window is minimised */
    if(!_mesh || _width <= 0 || _height <= 0) return;

    /* With the camera on +Z at distance d a corner lands in view space at
       rotation*corner + (0, 0, -d), so it is seen at depth d - z and is inside
       the frustum once |x| <= (d - z)*tan(half horizontal FOV), and the same
       for y. Rearranged, that corner requires d >= z + |x|/tan(half horizontal
       FOV); the largest of the eight requirements fits the whole box. */
    const Matrix rotation = cameraRotation();
    const float tanHorizontal = TanHalfFov*float(_width)/float(_height);
    float distance = 0.0f;
    for(int i = 0; i != 8; ++i) {
        const Vec3 corner = transformVector(rotation, {
            i & 1 ? _halfSize.x : -_halfSize.x,
            i & 2 ? _halfSize.y : -_halfSize.y,
            i & 4 ? _halfSize.z : -_halfSize.z});
        distance = std::max({distance,
            corner.z + std::abs(corner.x)/tanHorizontal,
            corner.z + std::abs(corner.y)/TanHalfFov});
    }

    /* A box with no size at all (a model of a single point) needs no distance;
       keep the fixed one rather than clamping to the nearest limit */
    _distance = std::clamp(distance > 0.0f ? distance*FrameMargin : 3.0f,
        MinDistance, MaxDistance);
    _target = Vec3{};
    _needsDraw = true;
}

void ModelViewer::draw() {
    _needsDraw = false;
    /* A minimized window */
    if(_width <= 0 || _height <= 0) return;

    glViewport(0, 0, _width, _height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if(_mesh) {
        /* Camera sitting on +Z, looking at the orbit target: shift the world by
           the pan offset first, rotate it (azimuth around Y, then elevation
           around X), then push it away from the camera. Increasing the azimuth
           spins the model to the right, which is what a rightward MMB drag
           should do. */
        const Matrix view = translation({0.0f, 0.0f, -_distance})*
            cameraRotation()*translation(_target*-1.0f);
        /* The near/far planes only have to cover the camera distance range plus
           the unit-sized model, not arbitrary scene extents */
        _shader.use(view*_model,
            perspective(TanHalfFov, float(_width)/float(_height), 0.05f, 100.0f));

        glBindVertexArray(_vertexArray);
        const GLsizei count = GLsizei(_mesh->triangleCount()*3);
        if(_mesh->indices.empty())
            glDrawArrays(GL_TRIANGLES, 0, count);
        else
            glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr);
    }

    if(const char* const text = overlayText()) {
        float scale;
        glfwGetWindowContentScale(_window, &scale, nullptr);
        _textOverlay.draw(text, TextSize*scale, _width, _height);
    }

    glfwSwapBuffers(_window);
}

const char* ModelViewer::overlayText() const {
    if(_help == Help::Controls) return ControlsText;
    if(_help == Help::Licenses) return LicensesText;
    if(_help == Help::OpenWithAdded) return OpenWithAddedText;
    if(_help == Help::OpenWithRemoved) return OpenWithRemovedText;
    if(_load) return glfwGetTime() - _load->startTime >= LoadingTextDelay ? "Loading..." : nullptr;
    if(!_error.empty()) return _error.c_str();
    if(!_mesh) return "Drop a 3D model here, or press Ctrl + O to open one.\n\n"
        "F1 shows the controls.\n"
        "F2 adds the viewer to the \"Open with\" menu, or removes it.";
    return nullptr;
}

void ModelViewer::update() {
    if(_load && waitForLoading(0.0)) finishLoading();
    std::string filename;
    if(finishFileDialog(_window, WindowTitle, filename) && !filename.empty())
        startLoading(filename);
    if(_needsDraw) draw();

    /* Sleeps until there is any input, so an idle viewer uses no CPU time. Nobody
       tells when a file dialog is done, so that has to be checked regularly. */
    if(isFileDialogOpen()) {
        glfwWaitEventsTimeout(0.1);
    } else if(_load && glfwGetTime() - _load->startTime < LoadingTextDelay) {
        glfwWaitEventsTimeout(LoadingTextDelay);
        _needsDraw = true;
    } else {
        glfwWaitEvents();
    }
}

void ModelViewer::keyPressed(int key, int modifiers) {
    /* Blender's Frame Selected and Frame All; there is no selection here, so
       both fit the whole model */
    if(key == GLFW_KEY_HOME || key == GLFW_KEY_KP_DECIMAL) {
        frameModel();
    } else if(key == GLFW_KEY_LEFT || key == GLFW_KEY_RIGHT) {
        browse(key == GLFW_KEY_RIGHT);
    } else if(key == GLFW_KEY_F1) {
        _help = _help == Help::Controls ? Help::Licenses :
            _help == Help::Licenses ? Help::None : Help::Controls;
        _needsDraw = true;
    } else if(key == GLFW_KEY_F2) {
        const bool remove = isInOpenWith();
        if(remove ? removeFromOpenWith() : addToOpenWith())
            _help = remove ? Help::OpenWithRemoved : Help::OpenWithAdded;
        else
            showErrorDialog(_window, WindowTitle, "Cannot change the \"Open with\" menu.");
        _needsDraw = true;
    } else if(key == GLFW_KEY_ESCAPE) {
        if(_help == Help::None) glfwSetWindowShouldClose(_window, GLFW_TRUE);
        _help = Help::None;
        _needsDraw = true;
    } else if(letter(key) == GLFW_KEY_O && (modifiers & GLFW_MOD_CONTROL)) {
        openFileDialog(_window);
    } else if(letter(key) == GLFW_KEY_U && _mesh) {
        _zUp = !_zUp;
        _upSwitched = true;
        updateTransform();
        frameModel();
    }
}

void ModelViewer::mouseButton(int button, int action, int modifiers) {
    /* The first button that goes down decides, together with the modifier pressed
       at this moment, what the drag will do until it is released */
    if(action == GLFW_RELEASE) {
        if(button == _dragButton) _dragMode = DragMode::None;
        return;
    }
    if(_dragMode != DragMode::None) return;

    _dragButton = button;
    if(button == GLFW_MOUSE_BUTTON_RIGHT)
        _dragMode = DragMode::Pan;
    else if(button != GLFW_MOUSE_BUTTON_LEFT && button != GLFW_MOUSE_BUTTON_MIDDLE)
        return;
    else if(modifiers & GLFW_MOD_SHIFT)
        _dragMode = DragMode::Pan;
    else if(modifiers & GLFW_MOD_CONTROL)
        _dragMode = DragMode::Zoom;
    else
        _dragMode = DragMode::Orbit;
}

void ModelViewer::mouseMoved(double x, double y) {
    float deltaX = float(x - _mouseX), deltaY = float(y - _mouseY);
    _mouseX = x;
    _mouseY = y;
    int windowWidth, windowHeight;
    glfwGetWindowSize(_window, &windowWidth, &windowHeight);
    if(_dragMode == DragMode::None || windowHeight <= 0) return;

    if(_dragMode == DragMode::Pan) {
        /* Move the orbit target so the model follows the cursor 1:1. The
           distance is converted to world units at the target's depth, then
           rotated from camera space to world space. The inverse of a rotation
           is its transpose, so the camera axes in world space are the rows. */
        const Matrix rotation = cameraRotation();
        const float unitsPerPixel = 2.0f*_distance*TanHalfFov/float(windowHeight);
        const Vec3 right{rotation.m[0][0], rotation.m[1][0], rotation.m[2][0]};
        const Vec3 up{rotation.m[0][1], rotation.m[1][1], rotation.m[2][1]};
        _target = _target + (right*-deltaX + up*deltaY)*unitsPerPixel;
    } else {
        /* These go by how far the hand moves, so undo the display scaling where
           the mouse position isn't free of it already */
        float scale;
        glfwGetWindowContentScale(_window, &scale, nullptr);
        scale *= float(windowHeight)/float(_height > 0 ? _height : windowHeight);
        deltaX /= scale;
        deltaY /= scale;
        if(_dragMode == DragMode::Orbit) {
            /* Elevation is clamped just short of the poles so dragging past the
               top/bottom stops there instead of continuing into an upside-down
               view */
            _azimuth += deltaX*OrbitDegreesPerPixel;
            _elevation = std::clamp(_elevation + deltaY*OrbitDegreesPerPixel, -89.0f, 89.0f);
        } else {
            /* Dragging up (negative y) zooms in */
            _distance = std::clamp(_distance*std::pow(DragZoomStep, deltaY),
                MinDistance, MaxDistance);
        }
    }
    _needsDraw = true;
}

void ModelViewer::mouseScrolled(double offset) {
    /* One notch is a 1.2x step, like Blender; scrolling up (positive y) zooms
       in. Exponential so fractional or multi-notch deltas behave sensibly. */
    _distance = std::clamp(_distance*std::pow(WheelZoomStep, -float(offset)),
        MinDistance, MaxDistance);
    _needsDraw = true;
}

GLFWwindow* createWindow() {
    if(!glfwInit()) return nullptr;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    /* 4x MSAA to smooth the silhouette of low-poly meshes. It's only a nicety,
       GLFW goes without it if the driver doesn't have it. */
    glfwWindowHint(GLFW_SAMPLES, 4);
    /* The size below is for a display without scaling */
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    /* What a Linux desktop knows the application by */
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "simple_3d_model_viewer");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "simple_3d_model_viewer");
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "simple_3d_model_viewer");

    GLFWwindow* window = glfwCreateWindow(1280, 720, WindowTitle, nullptr, nullptr);
    if(!window) return nullptr;
    glfwMakeContextCurrent(window);
    if(!gladLoadGL(glfwGetProcAddress)) return nullptr;
    /* Don't draw faster than the display can show */
    glfwSwapInterval(1);

    /* Title bar, Alt+Tab and taskbar entry of the running app. The icon that
       Explorer shows for the .exe itself is a Windows resource instead, see
       resources/viewer.rc, and Wayland has no icons for windows at all. */
    if(glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
        /* GLFW copies the pixels, it just doesn't promise to in the type */
        const GLFWimage icon{WindowIconData::Size, WindowIconData::Size,
            const_cast<unsigned char*>(WindowIconData::Pixels)};
        glfwSetWindowIcon(window, 1, &icon);
    }
    return window;
}

}  // namespace

int main(int argc, char** argv) {
    glfwSetErrorCallback([](int, const char* message) {
        std::fprintf(stderr, "GLFW: %s\n", message);
    });

    /* Without a message the viewer would just never appear */
    GLFWwindow* const window = createWindow();
    ModelViewer viewer;
    if(!window || !viewer.create(window)) {
        showErrorDialog(window, WindowTitle,
            "Cannot create an OpenGL 3.3 window. Updating the graphics driver may help.");
        glfwTerminate();
        return 1;
    }

    /* The model file can be passed as the first command-line argument. Without
       one, show the sample model when started from the project root. It isn't
       there on anyone else's machine, which is nothing to complain about. */
    std::string filename = argc > 1 ? argv[1] : "";
    const char* const sample = "test_geometry/model.obj";
    std::error_code errorCode;
    if(filename.empty() && std::filesystem::exists(sample, errorCode)) filename = sample;
    if(!filename.empty()) {
        viewer.startLoading(filename);
        /* Most files are done in no time. Drawing an empty window first would only
           delay them, as the upload has to wait until the driver is through. */
        viewer.waitForLoading(0.05);
    }

    while(!glfwWindowShouldClose(window)) viewer.update();

    closeFileDialog();
    /* A load can't be interrupted, so rather than waiting for it leave it to the
       system to clean up */
    if(viewer.isLoading()) std::_Exit(0);
    glfwTerminate();
    return 0;
}
