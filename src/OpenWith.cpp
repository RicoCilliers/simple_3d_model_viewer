#include "OpenWith.h"

#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#else
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifdef _WIN32

/* The ANSI variants of the Windows functions take and return UTF-8 thanks to
   resources/utf8.manifest */

namespace {

/** Describes how to open a file, and each extension refers to it */
constexpr const char* TypeKey = "Software\\Classes\\Simple3DModelViewer";
constexpr const char* TypeName = "Simple3DModelViewer";

constexpr const char* ExtensionKeys[]{
    "Software\\Classes\\.obj\\OpenWithProgids",
    "Software\\Classes\\.fbx\\OpenWithProgids",
    "Software\\Classes\\.glb\\OpenWithProgids",
    "Software\\Classes\\.gltf\\OpenWithProgids",
    "Software\\Classes\\.ply\\OpenWithProgids",
    "Software\\Classes\\.stl\\OpenWithProgids"
};

/** Full path of the viewer in quotes */
std::string quotedProgram() {
    std::string path(32768, '\0');
    path.resize(GetModuleFileNameA(nullptr, path.data(), DWORD(path.size())));
    return '"' + path + '"';
}

std::string openCommand() { return quotedProgram() + " \"%1\""; }

bool setValue(const std::string& key, const char* name, const std::string& value) {
    return RegSetKeyValueA(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ,
        value.c_str(), DWORD(value.size() + 1)) == ERROR_SUCCESS;
}

/** Makes Explorer notice without signing out */
void notifyExplorer() {
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

}  // namespace

bool isInOpenWith() {
    std::string command(65536, '\0');
    DWORD size = DWORD(command.size());
    if(RegGetValueA(HKEY_CURRENT_USER, (std::string{TypeKey} + "\\shell\\open\\command").c_str(),
        nullptr, RRF_RT_REG_SZ, nullptr, command.data(), &size) != ERROR_SUCCESS) return false;
    for(const char* const extension: ExtensionKeys)
        if(RegGetValueA(HKEY_CURRENT_USER, extension, TypeName, RRF_RT_ANY, nullptr, nullptr,
            nullptr) != ERROR_SUCCESS) return false;
    return command.c_str() == openCommand();
}

bool addToOpenWith() {
    const std::string key = TypeKey;
    bool success = setValue(key, nullptr, "3D model") &&
        setValue(key + "\\DefaultIcon", nullptr, quotedProgram() + ",0") &&
        setValue(key + "\\shell\\open\\command", nullptr, openCommand());
    for(const char* const extension: ExtensionKeys)
        success = success && setValue(extension, TypeName, "");
    notifyExplorer();
    return success;
}

bool removeFromOpenWith() {
    /* The keys of the extensions are shared with other programs, so only the value
       in them goes */
    for(const char* const extension: ExtensionKeys)
        RegDeleteKeyValueA(HKEY_CURRENT_USER, extension, TypeName);
    const LSTATUS status = RegDeleteTreeA(HKEY_CURRENT_USER, TypeKey);
    notifyExplorer();
    return status == ERROR_SUCCESS;
}

#else

namespace {

/* The formats that Linux has no type for */
constexpr const char* MissingTypes =
R"(<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-fbx">
    <comment>FBX model</comment>
    <glob pattern="*.fbx"/>
  </mime-type>
  <mime-type type="application/x-ply">
    <comment>PLY model</comment>
    <glob pattern="*.ply"/>
  </mime-type>
</mime-info>
)";

/** Where programs and file types of the current user are described */
std::filesystem::path dataDirectory() {
    const char* const directory = std::getenv("XDG_DATA_HOME");
    if(directory && directory[0] == '/') return directory;
    const char* const home = std::getenv("HOME");
    return std::filesystem::path{home ? home : ""}/".local/share";
}

std::filesystem::path desktopFile() {
    return dataDirectory()/"applications/simple_3d_model_viewer.desktop";
}

std::filesystem::path typeFile() {
    return dataDirectory()/"mime/packages/simple_3d_model_viewer.xml";
}

std::string desktopEntry() {
    std::error_code error;
    std::string program;
    for(const char c: std::filesystem::read_symlink("/proc/self/exe", error).string()) {
        /* Escaped once for being inside quotes and once more for being in this
           kind of file */
        if(c == '\\') program += "\\\\\\";
        else if(c == '"' || c == '`' || c == '$') program += "\\\\";
        else if(c == '%') program += '%';
        program += c;
    }
    return "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Simple 3D Model Viewer\n"
        "Exec=\"" + program + "\" %f\n"
        "Terminal=false\n"
        "Categories=Graphics;3DGraphics;Viewer;\n"
        "MimeType=model/obj;application/x-fbx;model/gltf-binary;model/gltf+json;application/x-ply;model/stl;\n";
}

bool write(const std::filesystem::path& filename, const std::string& content) {
    std::error_code error;
    std::filesystem::create_directories(filename.parent_path(), error);
    std::ofstream file{filename, std::ios::binary};
    file << content;
    file.close();
    return bool(file);
}

/** Without these programs the change shows up after signing in again, or later */
void updateDatabase(const char* program, const std::filesystem::path& directory) {
    const pid_t child = fork();
    if(child == 0) {
        execlp(program, program, directory.c_str(), static_cast<char*>(nullptr));
        _exit(0);
    }
    if(child > 0) waitpid(child, nullptr, 0);
}

void updateDatabases() {
    updateDatabase("update-mime-database", dataDirectory()/"mime");
    updateDatabase("update-desktop-database", dataDirectory()/"applications");
}

}  // namespace

bool isInOpenWith() {
    std::ifstream file{desktopFile(), std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{file}, {}} == desktopEntry();
}

bool addToOpenWith() {
    const bool success = write(typeFile(), MissingTypes) && write(desktopFile(), desktopEntry());
    updateDatabases();
    return success;
}

bool removeFromOpenWith() {
    std::error_code error;
    std::filesystem::remove(typeFile(), error);
    const bool success = std::filesystem::remove(desktopFile(), error);
    updateDatabases();
    return success;
}

#endif
