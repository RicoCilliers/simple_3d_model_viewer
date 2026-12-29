#ifndef Simple3dModelViewer_TextOverlay_h
#define Simple3dModelViewer_TextOverlay_h
/*
    Text on top of the model.
*/

#include <string_view>

#include <glad/gl.h>

class TextOverlay {
    public:
        /** Set up everything needed for drawing. Needs an OpenGL context;
            returns @cpp false @ce if the driver refuses the shader. */
        bool create();

        /** Draw text in the middle of the window, on a dark panel
         *
         * @param text      lines separated by newlines, in the characters that
         *      @ref FontData has. All lines start at the same column.
         * @param textSize  height of a character in pixels. Smaller if the text
         *      wouldn't fit into the window otherwise.
         * @param width     size of the framebuffer
         * @param height    size of the framebuffer
         */
        void draw(std::string_view text, float textSize, int width, int height) const;

    private:
        GLuint _program = 0;
        GLuint _texture = 0;
        GLuint _vertexArray = 0;
        GLuint _buffer = 0;
};

#endif
