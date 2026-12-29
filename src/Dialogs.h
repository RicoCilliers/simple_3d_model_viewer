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

/** @brief Ask for a model file to open
 *
 * On Windows this returns once the user is done. On Linux the dialog belongs to
 * another program, zenity or kdialog, and stays open while the viewer goes on.
 * Either way @ref finishFileDialog() has the answer.
 */
void openFileDialog(GLFWwindow* window);

/** @brief Whether @ref finishFileDialog() still has something to return */
bool isFileDialogOpen();

/** @brief Get the result of the dialog
 *
 * Returns @cpp false @ce if there is none yet. An empty @p filename means that the
 * user cancelled.
 */
bool finishFileDialog(GLFWwindow* window, const char* title, std::string& filename);

/** @brief Close the dialog without a result, if there is one */
void closeFileDialog();

#endif
