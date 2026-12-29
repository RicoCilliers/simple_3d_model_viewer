#ifndef Simple3dModelViewer_FontData_h
#define Simple3dModelViewer_FontData_h
/*
    The characters of the on-screen text as pictures, see tools/make_font.py.
*/

namespace FontData {

/** Size of a character in pixels */
constexpr int Width = 16, Height = 32;

/** Printable ASCII, starting with the space, and then ©Åöø */
constexpr int Count = 95 + 4;

/** Coverage from 0 to 15, two pixels per byte with the left one in the high bits,
    character after character and each of them top-down */
extern const unsigned char Pixels[Count*Width*Height/2];

}  // namespace FontData

#endif
