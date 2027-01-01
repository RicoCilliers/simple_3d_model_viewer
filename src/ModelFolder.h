#ifndef Simple3dModelViewer_ModelFolder_h
#define Simple3dModelViewer_ModelFolder_h
/*
    The other models in the folder of a file, for going through them one by one.
*/

#include <cstddef>
#include <optional>
#include <string>

/** @brief A model in a folder */
struct FolderEntry {
    /** In UTF-8, with the same directory in front as the file it was found from */
    std::string filename;
    /** Position among the models in the folder, the first one is 1 */
    std::size_t position;
    std::size_t count;
};

/** @brief Find the model after @p filename, or before it if @p forward is @cpp false @ce
 *
 * The models are sorted by name, with numbers in order of their value, and the
 * first one follows the last. Nothing is returned if there is no other model.
 *
 * The folder is read on every call, so files can come and go. Files that are only
 * in the cloud are left out, as opening one would download it.
 */
std::optional<FolderEntry> findNextModel(const std::string& filename, bool forward);

#endif
