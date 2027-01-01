#include "Dialogs.h"

#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

/* The ANSI variants of the Windows functions take and return UTF-8 thanks to
   resources/utf8.manifest */

void showErrorDialog([[maybe_unused]] GLFWwindow* window, const char* title, const std::string& message) {
    std::fprintf(stderr, "%s\n", message.c_str());

    #ifdef _WIN32
    MessageBoxA(window ? glfwGetWin32Window(window) : nullptr, message.c_str(),
        title, MB_OK | MB_ICONERROR);
    #else
    /* The program is started directly and not through a shell, so nothing in a
       file name can be taken for a command. The process in between exits right
       away, which leaves nobody waiting for the message box. */
    const pid_t child = fork();
    if(child == 0) {
        if(fork() == 0) {
            const std::string titleOption = std::string{"--title="} + title;
            const std::string textOption = "--text=" + message;
            /* Each of these returns only if the program isn't there */
            execlp("zenity", "zenity", "--error", "--no-markup", titleOption.c_str(),
                textOption.c_str(), static_cast<char*>(nullptr));
            execlp("kdialog", "kdialog", "--title", title, "--error",
                message.c_str(), static_cast<char*>(nullptr));
            execlp("xmessage", "xmessage", "-center", message.c_str(),
                static_cast<char*>(nullptr));
        }
        _exit(0);
    }
    if(child > 0) waitpid(child, nullptr, 0);
    #endif
}

#ifdef _WIN32

namespace {

bool hasResult = false;
char result[32768];

}  // namespace

void openFileDialog(GLFWwindow* window) {
    OPENFILENAMEA options{};
    options.lStructSize = sizeof(options);
    options.hwndOwner = glfwGetWin32Window(window);
    options.lpstrFilter = "3D models\0*.obj;*.fbx;*.glb;*.gltf;*.ply;*.stl\0All files\0*.*\0";
    options.lpstrFile = result;
    options.nMaxFile = sizeof(result);
    options.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    result[0] = '\0';
    if(!GetOpenFileNameA(&options)) result[0] = '\0';
    hasResult = true;
}

bool isFileDialogOpen() { return hasResult; }

bool finishFileDialog(GLFWwindow*, const char*, std::string& filename) {
    if(!hasResult) return false;
    hasResult = false;
    filename = result;
    return true;
}

void closeFileDialog() {}

#else

namespace {

/** The process showing the dialog, or 0 if there is none */
pid_t dialog = 0;
/** What it prints comes out here */
int dialogOutput = -1;
std::string result;

/** Exit code that the dialog programs don't use themselves */
constexpr int NoDialogProgram = 127;

}  // namespace

void openFileDialog(GLFWwindow*) {
    int ends[2];
    if(dialog || pipe(ends) != 0) return;

    dialog = fork();
    if(dialog == 0) {
        dup2(ends[1], STDOUT_FILENO);
        close(ends[0]);
        close(ends[1]);
        execlp("zenity", "zenity", "--file-selection", "--title=Open a 3D model",
            "--file-filter=3D models | *.obj *.fbx *.glb *.gltf *.ply *.stl *.OBJ *.FBX *.GLB *.GLTF *.PLY *.STL",
            "--file-filter=All files | *", static_cast<char*>(nullptr));
        execlp("kdialog", "kdialog", "--title", "Open a 3D model", "--getopenfilename", ".",
            "3D models (*.obj *.fbx *.glb *.gltf *.ply *.stl *.OBJ *.FBX *.GLB *.GLTF *.PLY *.STL)",
            static_cast<char*>(nullptr));
        _exit(NoDialogProgram);
    }
    close(ends[1]);
    if(dialog < 0) {
        close(ends[0]);
        dialog = 0;
        return;
    }
    dialogOutput = ends[0];
    fcntl(dialogOutput, F_SETFL, O_NONBLOCK);
    fcntl(dialogOutput, F_SETFD, FD_CLOEXEC);
    result.clear();
}

bool isFileDialogOpen() { return dialog != 0; }

bool finishFileDialog(GLFWwindow* window, const char* title, std::string& filename) {
    if(!dialog) return false;

    char buffer[4096];
    ssize_t size;
    while((size = read(dialogOutput, buffer, sizeof(buffer))) > 0)
        result.append(buffer, std::size_t(size));
    /* 0 is the end of the output, -1 means that there is nothing at the moment */
    if(size < 0) return false;

    int status = 0;
    waitpid(dialog, &status, 0);
    close(dialogOutput);
    dialog = 0;
    /* The file name ends with a newline, which it may also contain */
    if(!result.empty()) result.pop_back();
    filename = result;
    if(WIFEXITED(status) && WEXITSTATUS(status) == NoDialogProgram)
        showErrorDialog(window, title, "Opening files this way needs zenity or kdialog. "
            "You can also drop a file into the window.");
    return true;
}

void closeFileDialog() {
    if(dialog) kill(dialog, SIGTERM);
}

#endif
