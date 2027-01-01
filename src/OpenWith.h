#ifndef Simple3dModelViewer_OpenWith_h
#define Simple3dModelViewer_OpenWith_h
/*
    The entry in the "Open with" menu of the file manager. It is only ever made when
    asked for, belongs to the current user and needs no administrator rights.
*/

/** @brief Whether the entry is there and starts this copy of the viewer
 *
 * It is @cpp false @ce after the viewer was moved, or replaced by a version that
 * supports more formats. Adding it again brings it up to date.
 */
bool isInOpenWith();

/** @brief Add the entry for all supported formats
 *
 * What a double click opens stays as it is, that choice is up to the user.
 */
bool addToOpenWith();

/** @brief Remove everything that @ref addToOpenWith() made */
bool removeFromOpenWith();

#endif
