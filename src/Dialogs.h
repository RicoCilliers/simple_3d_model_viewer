#ifndef Simple3dModelViewer_Dialogs_h
#define Simple3dModelViewer_Dialogs_h
/*
    Native dialogs, which GLFW doesn't have.
*/

#include <string>

struct GLFWwindow;

/** @brief Show an error message
 *
 * On Windows this returns once the message is closed. On Linux it is shown by
 * whichever of zenity, kdialog and xmessage is installed, and the viewer goes on
 * right away; the message is printed to the terminal as well.
 *
 * @param window    window to put the message on top of, may be null
 * @param title     title of the message box
 * @param message   text in UTF-8
 */
void showErrorDialog(GLFWwindow* window, const char* title, const std::string& message);

#endif
