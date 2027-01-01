#include "ModelFolder.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <vector>

#include "ModelLoader.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlwapi.h>
#endif

namespace {

#ifdef _WIN32

/** Whether @p a comes before @p b in Explorer. Names that only differ in case are the
    same there, but the order has to be definite. */
bool isBefore(const std::filesystem::path& a, const std::filesystem::path& b) {
    const int order = StrCmpLogicalW(a.c_str(), b.c_str());
    return order != 0 ? order < 0 : a.native() < b.native();
}

#else

bool isDigit(char c) { return c >= '0' && c <= '9'; }

char lowercase(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

/** Whether @p first comes before @p second like in most file managers: part2 before
    part10, and upper and lower case are the same */
bool isBefore(const std::filesystem::path& first, const std::filesystem::path& second) {
    const std::string& a = first.native();
    const std::string& b = second.native();
    std::size_t i = 0, j = 0;
    while(i != a.size() && j != b.size()) {
        if(isDigit(a[i]) && isDigit(b[j])) {
            /* Without leading zeros the longer number is the bigger one */
            while(i != a.size() && a[i] == '0') ++i;
            while(j != b.size() && b[j] == '0') ++j;
            std::size_t endA = i, endB = j;
            while(endA != a.size() && isDigit(a[endA])) ++endA;
            while(endB != b.size() && isDigit(b[endB])) ++endB;
            if(endA - i != endB - j) return endA - i < endB - j;
            const int order = a.compare(i, endA - i, b, j, endB - j);
            if(order != 0) return order < 0;
            i = endA;
            j = endB;
        } else {
            const unsigned char x = static_cast<unsigned char>(lowercase(a[i++]));
            const unsigned char y = static_cast<unsigned char>(lowercase(b[j++]));
            if(x != y) return x < y;
        }
    }
    if(a.size() - i != b.size() - j) return a.size() - i < b.size() - j;
    /* Only the case or leading zeros differ, but the order has to be definite */
    return a < b;
}

#endif

/** Whether the content of a file has to be downloaded first */
bool isOnlineOnly([[maybe_unused]] const std::filesystem::path& path) {
    #ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_OFFLINE |
        FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS));
    #else
    return false;
    #endif
}

}  // namespace

std::optional<FolderEntry> findNextModel(const std::string& filename, bool forward) {
    const std::filesystem::path path = std::filesystem::u8path(filename);
    const std::filesystem::path folder = path.parent_path();

    std::error_code error;
    std::vector<std::filesystem::path> names;
    std::filesystem::directory_iterator i{folder.empty() ? "." : folder, error};
    for(const std::filesystem::directory_iterator end; !error && i != end; i.increment(error)) {
        const std::filesystem::path name = i->path().filename();
        std::error_code ignored;
        /* A dot in front hides a file on Linux, and macOS leaves such files with the
           extension of the real one on shared drives */
        if(name.native()[0] != '.' && ModelLoader::isSupported(name.u8string()) &&
            i->is_regular_file(ignored) && !isOnlineOnly(i->path()))
            names.push_back(name);
    }
    if(names.empty()) return {};
    std::sort(names.begin(), names.end(), isBefore);

    /* The file itself isn't in the list if it was deleted in the meantime or has an
       unusual extension. Then it goes on from where it would be. */
    const std::filesystem::path current = path.filename();
    const std::size_t count = names.size();
    const std::size_t position = std::size_t(
        std::lower_bound(names.begin(), names.end(), current, isBefore) - names.begin());
    const bool found = position != count && names[position].native() == current.native();
    if(found && count == 1) return {};
    const std::size_t next = forward ? (position + found) % count : (position + count - 1) % count;
    return FolderEntry{(folder/names[next]).u8string(), next + 1, count};
}
