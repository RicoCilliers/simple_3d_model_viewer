#include "PlyLoader.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <exception>
#include <fstream>
#include <vector>

#include "TextReader.h"

/*
    A PLY file starts with a text header that lists its elements, normally
    "vertex" and "face", with how many there are of each and which properties they
    have, in which order and of which type. The values follow in exactly that
    order, either as text with one element per line, or in binary without any
    padding. A property can also be a list, which starts with its own length.
*/

namespace PlyLoader {

namespace {

using namespace TextReader;

enum class Type { Int8, UInt8, Int16, UInt16, Int32, UInt32, Float, Double };

constexpr std::size_t TypeSizes[]{1, 1, 2, 2, 4, 4, 4, 8};

struct Property {
    std::string name;
    Type type;
    bool isList = false;
    /** Type of the length in front of a list */
    Type countType = Type::UInt8;
};

struct Element {
    std::string name;
    std::uint64_t count;
    std::vector<Property> properties;
};

enum class Format { Ascii, LittleEndian, BigEndian };

struct Header {
    Format format = Format::Ascii;
    std::vector<Element> elements;
};

bool parseType(const std::string& name, Type& type) {
    constexpr struct {
        const char* name;
        Type type;
    } names[]{
        {"char", Type::Int8}, {"int8", Type::Int8},
        {"uchar", Type::UInt8}, {"uint8", Type::UInt8},
        {"short", Type::Int16}, {"int16", Type::Int16},
        {"ushort", Type::UInt16}, {"uint16", Type::UInt16},
        {"int", Type::Int32}, {"int32", Type::Int32},
        {"uint", Type::UInt32}, {"uint32", Type::UInt32},
        {"float", Type::Float}, {"float32", Type::Float},
        {"double", Type::Double}, {"float64", Type::Double}
    };
    for(const auto& i: names) if(name == i.name) {
        type = i.type;
        return true;
    }
    return false;
}

std::vector<std::string> splitWords(const std::string& line) {
    std::vector<std::string> words;
    const char* const end = line.data() + line.size();
    for(const char* p = dropWhitespace(line.data(), end); p != end; p = dropWhitespace(p, end)) {
        const char* const wordEnd = dropNonWhitespace(p, end);
        words.emplace_back(p, wordEnd);
        p = wordEnd;
    }
    return words;
}

/** Leaves @p file at the first byte behind the header */
bool parseHeader(std::ifstream& file, Header& header) {
    char signature[3];
    if(!file.read(signature, 3) || std::memcmp(signature, "ply", 3) != 0) return false;

    bool hasFormat = false;
    for(std::string line; std::getline(file, line); ) {
        const std::vector<std::string> words = splitWords(line);
        if(words.empty() || words[0] == "comment" || words[0] == "obj_info") continue;

        if(words[0] == "end_header") return hasFormat;
        if(words[0] == "format" && words.size() >= 2) {
            if(words[1] == "ascii") header.format = Format::Ascii;
            else if(words[1] == "binary_little_endian") header.format = Format::LittleEndian;
            else if(words[1] == "binary_big_endian") header.format = Format::BigEndian;
            else return false;
            hasFormat = true;

        } else if(words[0] == "element" && words.size() == 3) {
            Element element;
            element.name = words[1];
            const char* const end = words[2].data() + words[2].size();
            const std::from_chars_result result = std::from_chars(words[2].data(), end, element.count);
            if(result.ec != std::errc{} || result.ptr != end) return false;
            header.elements.push_back(std::move(element));

        } else if(words[0] == "property" && !header.elements.empty()) {
            Property property;
            property.isList = words.size() == 5 && words[1] == "list";
            if(property.isList) {
                if(!parseType(words[2], property.countType) ||
                   property.countType == Type::Float || property.countType == Type::Double) return false;
            } else if(words.size() != 3) return false;
            if(!parseType(words[words.size() - 2], property.type)) return false;
            property.name = words.back();
            header.elements.back().properties.push_back(std::move(property));

        } else return false;
    }
    return false;
}

/** Reads the values of a binary file through a fixed-size buffer. All functions
    return @cpp false @ce at the end of the file. */
class BinaryReader {
    public:
        BinaryReader(std::ifstream& file, bool swapBytes):
            _file(file), _swapBytes{swapBytes}, _buffer(1 << 20) {}

        bool nextElement() { return true; }

        bool readFloat(Type type, float& value) {
            if(type == Type::Float) return read(value);
            double number;
            if(!readNumber(type, number)) return false;
            value = float(number);
            return true;
        }

        bool readInt(Type type, std::int64_t& value) { return readNumber(type, value); }

        bool skip(Type type) {
            char ignored[8];
            return readBytes(ignored, TypeSizes[std::size_t(type)]);
        }

        /** Reads a list of three in one go if the file has it in the form that nearly
            all of them use. Otherwise it returns @cpp false @ce and reads nothing. */
        bool readTriangle(const Property& property, std::uint32_t(&triangle)[3]) {
            if(_swapBytes || _size - _position < 13 || _buffer[_position] != 3 ||
               TypeSizes[std::size_t(property.countType)] != 1 ||
               (property.type != Type::Int32 && property.type != Type::UInt32)) return false;
            std::memcpy(triangle, _buffer.data() + _position + 1, 12);
            _position += 13;
            return true;
        }

    private:
        bool readBytes(char* output, std::size_t size) {
            if(_size - _position < size) {
                /* What is left goes to the front, and more is read behind it */
                std::memmove(_buffer.data(), _buffer.data() + _position, _size - _position);
                _size -= _position;
                _position = 0;
                _file.read(_buffer.data() + _size, std::streamsize(_buffer.size() - _size));
                _size += std::size_t(_file.gcount());
                if(_size < size) return false;
            }
            std::memcpy(output, _buffer.data() + _position, size);
            _position += size;
            return true;
        }

        template<class T> bool read(T& value) {
            char bytes[sizeof(T)];
            if(!readBytes(bytes, sizeof(T))) return false;
            if(_swapBytes) std::reverse(bytes, bytes + sizeof(T));
            std::memcpy(&value, bytes, sizeof(T));
            return true;
        }

        template<class T, class Result> bool readAs(Result& result) {
            T value;
            if(!read(value)) return false;
            result = Result(value);
            return true;
        }

        template<class Result> bool readNumber(Type type, Result& result) {
            switch(type) {
                case Type::Int8: return readAs<std::int8_t>(result);
                case Type::UInt8: return readAs<std::uint8_t>(result);
                case Type::Int16: return readAs<std::int16_t>(result);
                case Type::UInt16: return readAs<std::uint16_t>(result);
                case Type::Int32: return readAs<std::int32_t>(result);
                case Type::UInt32: return readAs<std::uint32_t>(result);
                case Type::Float: return readAs<float>(result);
                case Type::Double: return readAs<double>(result);
            }
            return false;
        }

        std::ifstream& _file;
        bool _swapBytes;
        std::vector<char> _buffer;
        /** Valid bytes in @ref _buffer, and how many of them are used up */
        std::size_t _size = 0, _position = 0;
};

/** The same for ASCII files, where every element is a line and the types only say
    how to store the values */
class AsciiReader {
    public:
        explicit AsciiReader(const std::string& filename): _reader{filename} {
            while(nextElement() && !(_end - _cursor >= 10 && std::memcmp(_cursor, "end_header", 10) == 0));
        }

        bool nextElement() {
            while(_reader.next(_cursor, _end))
                if((_cursor = dropWhitespace(_cursor, _end)) != _end) return true;
            return false;
        }

        bool readFloat(Type, float& value) { return parseFloat(_cursor, _end, value); }

        bool readInt(Type, std::int64_t& value) {
            std::int32_t number;
            if(!parseInt(_cursor, _end, number)) return false;
            value = number;
            return true;
        }

        bool skip(Type) {
            _cursor = dropWhitespace(_cursor, _end);
            if(_cursor == _end) return false;
            _cursor = dropNonWhitespace(_cursor, _end);
            return true;
        }

        bool readTriangle(const Property&, std::uint32_t(&)[3]) { return false; }

    private:
        LineReader _reader;
        const char* _cursor = nullptr;
        const char* _end = nullptr;
};

bool hasProperty(const Element& element, const char* name) {
    for(const Property& property: element.properties)
        if(!property.isList && property.name == name) return true;
    return false;
}

template<class Reader> bool skipProperty(Reader& reader, const Property& property) {
    std::int64_t count = 1;
    if(property.isList && !reader.readInt(property.countType, count)) return false;
    for(std::int64_t i = 0; i < count; ++i)
        if(!reader.skip(property.type)) return false;
    return true;
}

template<class Reader> bool readVertices(Reader& reader, const Element& element, Mesh& mesh) {
    const std::size_t count = std::size_t(element.count);
    mesh.positions.resize(count);
    if(hasProperty(element, "nx") && hasProperty(element, "ny") && hasProperty(element, "nz"))
        mesh.normals.resize(count);

    /* Where the value of each property goes, and how far apart the values of two
       vertices are. There's no agreement on how texture coordinates are called. */
    struct Output {
        float* data;
        std::size_t stride;
    };
    std::vector<Output> outputs;
    for(const Property& property: element.properties) {
        Output output{};
        const std::string& name = property.name;
        if(!property.isList && count) {
            if(name == "x") output = {&mesh.positions[0].x, 3};
            else if(name == "y") output = {&mesh.positions[0].y, 3};
            else if(name == "z") output = {&mesh.positions[0].z, 3};
            else if(!mesh.normals.empty() && name == "nx") output = {&mesh.normals[0].x, 3};
            else if(!mesh.normals.empty() && name == "ny") output = {&mesh.normals[0].y, 3};
            else if(!mesh.normals.empty() && name == "nz") output = {&mesh.normals[0].z, 3};
            else if(name == "s" || name == "u" || name == "texture_u" ||
                    name == "t" || name == "v" || name == "texture_v") {
                mesh.textureCoordinates.resize(count);
                output = {name == "s" || name == "u" || name == "texture_u" ?
                    &mesh.textureCoordinates[0].x : &mesh.textureCoordinates[0].y, 2};
            }
        }
        outputs.push_back(output);
    }

    for(std::size_t i = 0; i != count; ++i) {
        if(!reader.nextElement()) return false;
        for(std::size_t j = 0; j != outputs.size(); ++j) {
            const Property& property = element.properties[j];
            if(!(outputs[j].data ?
                reader.readFloat(property.type, outputs[j].data[i*outputs[j].stride]) :
                skipProperty(reader, property))) return false;
        }
    }
    return true;
}

/** Reads faces, or triangle strips, where -1 starts a new one. No file has room for
    more than @p faceLimit triangles, whatever its header says. */
template<class Reader> bool readFaces(Reader& reader, const Element& element, bool strips,
                                      std::uint64_t vertexCount, std::uint64_t faceLimit,
                                      Mesh& mesh, std::uint32_t& invalidFaces) {
    /* A triangle that uses a vertex twice has no area, and strips are full of them */
    const auto addTriangle = [&mesh](std::int64_t a, std::int64_t b, std::int64_t c) {
        if(a == b || b == c || a == c) return;
        mesh.indices.insert(mesh.indices.end(), {std::uint32_t(a), std::uint32_t(b), std::uint32_t(c)});
    };

    /* Exact for a mesh of triangles, which the big ones are. The array growing step
       by step would take up to three times the memory. */
    if(!strips) mesh.indices.reserve(std::size_t(std::min(element.count, faceLimit))*3);

    for(std::uint64_t i = 0; i != element.count; ++i) {
        if(!reader.nextElement()) return false;
        for(const Property& property: element.properties) {
            if(!property.isList || (property.name != "vertex_indices" && property.name != "vertex_index")) {
                if(!skipProperty(reader, property)) return false;
                continue;
            }

            /* Makes a big scan load noticeably faster */
            std::uint32_t triangle[3];
            if(!strips && reader.readTriangle(property, triangle)) {
                if(triangle[0] < vertexCount && triangle[1] < vertexCount && triangle[2] < vertexCount)
                    addTriangle(triangle[0], triangle[1], triangle[2]);
                else ++invalidFaces;
                continue;
            }

            std::int64_t count;
            if(!reader.readInt(property.countType, count)) return false;
            const std::size_t firstIndex = mesh.indices.size();
            bool valid = true;
            /* A polygon becomes a triangle fan like in the OBJ loader, so all it
               takes is the first corner and the previous one. A strip needs the
               previous two instead. */
            std::int64_t a = 0, b = 0, index;
            for(std::int64_t j = 0, corner = 0; j < count; ++j) {
                if(!reader.readInt(property.type, index)) return false;
                if(strips && index == -1) {
                    corner = 0;
                    continue;
                }
                if(index < 0 || std::uint64_t(index) >= vertexCount) valid = false;
                if(corner >= 2 && valid) {
                    /* Every other triangle of a strip runs the other way around */
                    if(strips && corner % 2) addTriangle(b, a, index);
                    else addTriangle(a, b, index);
                }
                if(corner == 0 || (strips && corner >= 2)) a = corner == 0 ? index : b;
                if(corner != 0) b = index;
                ++corner;
            }
            if(!valid) {
                mesh.indices.resize(firstIndex);
                ++invalidFaces;
            }
        }
    }
    return true;
}

template<class Reader> bool readElements(Reader& reader, const Header& header,
                                         std::uint64_t vertexCount, std::uint64_t faceLimit,
                                         Mesh& mesh, std::uint32_t& invalidFaces) {
    for(const Element& element: header.elements) {
        if(element.properties.empty()) continue;
        if(element.name == "vertex") {
            if(!readVertices(reader, element, mesh)) return false;
        } else if(element.name == "face" || element.name == "tristrips") {
            if(!readFaces(reader, element, element.name == "tristrips", vertexCount,
                faceLimit, mesh, invalidFaces)) return false;
        } else for(std::uint64_t i = 0; i != element.count; ++i) {
            if(!reader.nextElement()) return false;
            for(const Property& property: element.properties)
                if(!skipProperty(reader, property)) return false;
        }
    }
    return true;
}

/** Smooth normals, where bigger triangles count for more */
void generateNormals(Mesh& mesh) {
    mesh.normals.resize(mesh.positions.size());
    for(std::size_t i = 0; i != mesh.indices.size(); i += 3) {
        const std::uint32_t a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        const Vec3 normal = cross(mesh.positions[b] - mesh.positions[a],
                                  mesh.positions[c] - mesh.positions[a]);
        mesh.normals[a] = mesh.normals[a] + normal;
        mesh.normals[b] = mesh.normals[b] + normal;
        mesh.normals[c] = mesh.normals[c] + normal;
    }
    for(Vec3& normal: mesh.normals) normal = normalizedOrZ(normal);
}

}  // namespace

std::optional<Mesh> loadPly(const std::string& filename, std::string& error,
                            std::uint32_t& invalidFaces) {
    invalidFaces = 0;
    std::ifstream file{filename, std::ios::binary | std::ios::ate};
    if(!file) {
        error = "Cannot open " + filename;
        return {};
    }
    const std::uint64_t fileSize = std::uint64_t(std::streamoff(file.tellg()));
    file.seekg(0);

    try {
        Header header;
        if(!parseHeader(file, header)) {
            error = filename + " is not a PLY file, or its header is damaged";
            return {};
        }

        const Element* vertices = nullptr;
        bool hasFaces = false;
        for(const Element& element: header.elements) {
            if(element.name == "vertex") {
                if(vertices) {
                    error = filename + " has more than one list of vertices";
                    return {};
                }
                vertices = &element;
            }
            if((element.name == "face" || element.name == "tristrips") && element.count)
                hasFaces = true;
        }
        if(!vertices || !vertices->count || !hasProperty(*vertices, "x") ||
           !hasProperty(*vertices, "y") || !hasProperty(*vertices, "z")) {
            error = "No vertices found in " + filename;
            return {};
        }
        if(!hasFaces) {
            error = filename + (hasProperty(*vertices, "f_dc_0") ?
                " contains Gaussian splats" : " is a point cloud") +
                ". The viewer only shows models that have a surface.";
            return {};
        }
        /* A vertex takes at least a byte for each of the coordinates, so a damaged
           count can't ask for much more memory than the file is big */
        if(vertices->count > fileSize/3) {
            error = filename + " is damaged or cut off";
            return {};
        }
        if(vertices->count > 0x7fffffff) {
            error = filename + " has too many vertices for the viewer";
            return {};
        }

        Mesh mesh;
        mesh.zUp = true;
        bool success;
        if(header.format == Format::Ascii) {
            AsciiReader reader{filename};
            success = readElements(reader, header, vertices->count, fileSize/4, mesh, invalidFaces);
        } else {
            BinaryReader reader{file, header.format == Format::BigEndian};
            success = readElements(reader, header, vertices->count, fileSize/4, mesh, invalidFaces);
        }
        if(!success) {
            error = filename + " is damaged or cut off";
            return {};
        }
        if(mesh.indices.empty()) {
            error = "No usable faces in " + filename;
            return {};
        }
        if(mesh.normals.empty()) generateNormals(mesh);
        return mesh;

    } catch(const std::exception& e) {
        error = "Cannot load " + filename + ": " + e.what();
        return {};
    }
}

}  // namespace PlyLoader
