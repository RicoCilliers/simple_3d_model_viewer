#include "TextOverlay.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "FontData.h"
#include "Shader.h"

namespace {

constexpr const char* VertexShaderSource = R"(#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec3 textureCoordinates;

out vec3 interpolatedTextureCoordinates;

void main() {
    interpolatedTextureCoordinates = textureCoordinates;
    gl_Position = vec4(position, 0.0, 1.0);
}
)";

/* Characters are layers of the texture. The panel has a negative one. */
constexpr const char* FragmentShaderSource = R"(#version 330 core
in vec3 interpolatedTextureCoordinates;

uniform sampler2DArray font;

out vec4 fragmentColor;

void main() {
    /* Outside of the condition, as it needs derivatives */
    float coverage = texture(font, interpolatedTextureCoordinates).r;
    fragmentColor = interpolatedTextureCoordinates.z < 0.0 ?
        vec4(0.0, 0.0, 0.0, 0.65) : vec4(1.0, 1.0, 1.0, coverage);
}
)";

/** Height of a line, relative to the height of a character */
constexpr float LineSpacing = 1.15f;

/** Space around the text, in characters */
constexpr float Padding = 2.0f;

struct Vertex {
    float x, y;
    float u, v, layer;
};

/** Read one character of UTF-8 text and move past it. Returns its layer in the
    texture. The font has nothing that takes more than two bytes. */
int nextCharacter(std::string_view& text) {
    const unsigned char first = static_cast<unsigned char>(text[0]);
    text.remove_prefix(1);
    if(first >= ' ' && first <= '~') return first - ' ';
    if(first < 0xc0 || text.empty()) return '?' - ' ';

    const int character = (first & 0x1f) << 6 | (static_cast<unsigned char>(text[0]) & 0x3f);
    text.remove_prefix(1);
    switch(character) {
        case 0xa9: return 95; /* © */
        case 0xc5: return 96; /* Å */
        case 0xf6: return 97; /* ö */
        case 0xf8: return 98; /* ø */
        default: return '?' - ' ';
    }
}

}  // namespace

bool TextOverlay::create() {
    _program = createProgram(VertexShaderSource, FragmentShaderSource);
    if(!_program) return false;

    std::vector<unsigned char> pixels;
    pixels.reserve(sizeof(FontData::Pixels)*2);
    for(const unsigned char pair: FontData::Pixels) {
        pixels.push_back(static_cast<unsigned char>((pair >> 4)*17));
        pixels.push_back(static_cast<unsigned char>((pair & 15)*17));
    }
    glGenTextures(1, &_texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, _texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_R8, FontData::Width, FontData::Height,
        FontData::Count, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenVertexArrays(1, &_vertexArray);
    glBindVertexArray(_vertexArray);
    glGenBuffers(1, &_buffer);
    glBindBuffer(GL_ARRAY_BUFFER, _buffer);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
        reinterpret_cast<const void*>(offsetof(Vertex, u)));
    return true;
}

void TextOverlay::draw(std::string_view text, float textSize, int width, int height) const {
    struct Character {
        int column, line, layer;
    };
    std::vector<Character> characters;
    int columns = 0, lines = 1;
    for(int column = 0; !text.empty();) {
        if(text[0] == '\n') {
            text.remove_prefix(1);
            column = 0;
            ++lines;
            continue;
        }
        const int layer = nextCharacter(text);
        if(layer != 0) characters.push_back({column, lines - 1, layer});
        columns = std::max(columns, ++column);
    }

    /* Whole pixels, as text gets blurry in between */
    constexpr float aspectRatio = float(FontData::Width)/FontData::Height;
    const float panelColumns = float(columns) + 2.0f*Padding/aspectRatio;
    const float panelLines = float(lines)*LineSpacing + 2.0f*Padding;
    textSize = std::floor(std::min({textSize, float(height)/panelLines,
        float(width)/(panelColumns*aspectRatio)}));
    if(textSize < 1.0f) return;
    const float characterWidth = textSize*aspectRatio;
    const float left = std::floor((float(width) - characterWidth*float(columns))*0.5f);
    const float top = std::floor((float(height) - textSize*LineSpacing*float(lines))*0.5f);

    std::vector<Vertex> vertices;
    vertices.reserve((characters.size() + 1)*6);
    const auto rectangle = [&](float x, float y, float sizeX, float sizeY, int layer) {
        /* Two triangles */
        constexpr float corners[6][2]{{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}};
        for(const auto& corner: corners)
            vertices.push_back({(x + corner[0]*sizeX)*2.0f/float(width) - 1.0f,
                1.0f - (y + corner[1]*sizeY)*2.0f/float(height),
                corner[0], corner[1], float(layer)});
    };
    const float padding = Padding*textSize;
    rectangle(left - padding, top - padding, characterWidth*float(columns) + 2.0f*padding,
        textSize*LineSpacing*float(lines) + 2.0f*padding, -1);
    for(const Character& character: characters)
        rectangle(left + std::floor(float(character.column)*characterWidth),
            top + std::floor(float(character.line)*textSize*LineSpacing),
            characterWidth, textSize, character.layer);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(_program);
    glBindTexture(GL_TEXTURE_2D_ARRAY, _texture);
    glBindVertexArray(_vertexArray);
    glBindBuffer(GL_ARRAY_BUFFER, _buffer);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size()*sizeof(Vertex)),
        vertices.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(vertices.size()));
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}
