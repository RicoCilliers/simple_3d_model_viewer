#ifndef Simple3dModelViewer_TextReader_h
#define Simple3dModelViewer_TextReader_h
/*
    Line reading and tokenizing shared by the text formats, OBJ and ASCII PLY and STL.
    Everything is inline, as it runs in the innermost loops of the loaders.
*/

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <fast_float.h>

namespace TextReader {

/* All of them are plain ASCII: any byte up to and including space separates
   tokens. Comparing against that instead of calling isspace() keeps the hot
   loops free of locale lookups -- the same trick Blender's importer uses. */
inline bool isWhitespace(char c) {
    return c <= ' ';
}

/** @brief Skips whitespace, returns the first non-whitespace position */
inline const char* dropWhitespace(const char* p, const char* end) {
    while(p != end && isWhitespace(*p)) ++p;
    return p;
}

/** @brief Skips a token, returns the whitespace position after it */
inline const char* dropNonWhitespace(const char* p, const char* end) {
    while(p != end && !isWhitespace(*p)) ++p;
    return p;
}

/** @brief Matches @p keyword at @p p, followed by whitespace
 *
 * On success @p p is moved past the keyword and the whitespace behind it, so a
 * @cb{.obj} vn @ce line doesn't match the @cb{.obj} v @ce keyword.
 */
inline bool parseKeyword(const char*& p, const char* end, const char* keyword, std::size_t length) {
    if(std::size_t(end - p) < length + 1) return false;
    if(std::memcmp(p, keyword, length) != 0) return false;
    if(!isWhitespace(p[length])) return false;
    p += length + 1;
    return true;
}

/** @brief Parses a float, returns @cpp false @ce if @p p doesn't start with one
 *
 * fast_float rather than @ref std::from_chars: the standard library's float
 * parser is not the Eisel-Lemire algorithm, and measured ~130 ns per value on
 * the decimals an OBJ contains against ~35 ns here -- and a third of the load
 * time of a big model goes into this one call. The parsed values are identical,
 * including the @cpp nan @ce / @cpp inf @ce forms and out-of-range input, which
 * both reject.
 */
inline bool parseFloat(const char*& p, const char* end, float& value) {
    const char* start = dropWhitespace(p, end);
    /* from_chars() deliberately rejects a leading '+', such files exist */
    if(start != end && *start == '+') ++start;

    const fast_float::from_chars_result result = fast_float::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Parses an integer, returns @cpp false @ce if @p p doesn't start with one
 *
 * On failure @p p is left untouched, so a caller parsing a fixed number of
 * values stops at the first malformed one instead of resynchronizing.
 */
inline bool parseInt(const char*& p, const char* end, std::int32_t& value) {
    const char* const start = dropWhitespace(p, end);
    const std::from_chars_result result = std::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Reads a file line by line through a fixed-size buffer
 *
 * The parser needs one line at a time, so there is no reason to hold a whole
 * model file in memory: this keeps a chunk and carries the tail of a line that
 * got cut off by a chunk boundary over to the next read, which is the only
 * tricky part. Lines are returned without their newline and without a trailing
 * @cb{.obj} \\r @ce being stripped, because the tokenizer treats every byte up
 * to space as whitespace anyway.
 */
class LineReader {
    public:
        explicit LineReader(const std::string& filename):
            _file{filename, std::ios::binary}, _buffer(chunkSize) {}

        /** Whether the file could be opened */
        explicit operator bool() const { return bool(_file); }

        /** @brief Next line, or @cpp false @ce at the end of the file */
        bool next(const char*& begin, const char*& end) {
            while(true) {
                if(_consume != _size) {
                    char* const data = _buffer.data();
                    const char* const newline = static_cast<const char*>(
                        std::memchr(data + _consume, '\n', _size - _consume));
                    if(newline) {
                        begin = data + _consume;
                        end = newline;
                        _consume = std::size_t(newline - data) + 1;
                        return true;
                    }
                    if(_eof) {
                        /* Last line, without a trailing newline */
                        begin = data + _consume;
                        end = data + _size;
                        _consume = _size;
                        return true;
                    }

                } else if(_eof) {
                    return false;
                }

                /* Move the beginning of the unfinished line to the front and
                   read another chunk behind it */
                if(_consume) {
                    std::memmove(_buffer.data(), _buffer.data() + _consume, _size - _consume);
                    _size -= _consume;
                    _consume = 0;
                }
                if(_size == _buffer.size()) {
                    /* A single line longer than the chunk: an n-gon with
                       thousands of corners, or a very long comment */
                    _buffer.resize(_buffer.size()*2);
                }

                const std::size_t space = _buffer.size() - _size;
                _file.read(_buffer.data() + _size, std::streamsize(space));
                const std::size_t read = std::size_t(_file.gcount());
                _size += read;
                /* A short read means the file ended */
                if(read != space) _eof = true;
            }
        }

    private:
        /* Big enough that the per-chunk overhead disappears, small enough to
           stay out of the way of the mesh data */
        static constexpr std::size_t chunkSize = 1 << 20;

        std::ifstream _file;
        std::vector<char> _buffer;
        /** Valid bytes in @ref _buffer */
        std::size_t _size = 0;
        /** Offset of the start of the next line in @ref _buffer */
        std::size_t _consume = 0;
        bool _eof = false;
};

}  // namespace TextReader

#endif
