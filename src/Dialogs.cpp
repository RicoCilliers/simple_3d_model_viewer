#include "Dialogs.h"

#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

void showErrorDialog([[maybe_unused]] GLFWwindow* window, const char* title, const std::string& message) {
    std::fprintf(stderr, "%s\n", message.c_str());

    #ifdef _WIN32
    /* The ANSI variant takes UTF-8 thanks to resources/utf8.manifest */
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
