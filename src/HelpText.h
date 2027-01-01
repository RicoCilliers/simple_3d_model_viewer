#ifndef Simple3dModelViewer_HelpText_h
#define Simple3dModelViewer_HelpText_h
/*
    What F1 and F2 show. The font has only the characters listed in FontData.h.

    The licences of everything in third_party/ ask for their notices to come with
    the program, so a new library has to be added here too.
*/

#include "Version.h"

constexpr const char* ControlsText =
"Simple 3D Model Viewer " VIEWER_VERSION R"(

Left or middle drag   rotate
Right drag            move, also Shift + left or middle drag
Mouse wheel           zoom, also Ctrl + left or middle drag
Home                  fit the model into the window
U                     switch between Y and Z pointing up

Ctrl + O              open a file, or drop it into the window
Left, right arrow     previous, next model in the folder
Esc                   quit

F1                    licences
F2                    add to or remove from the "Open with" menu)";

constexpr const char* OpenWithAddedText =
R"(Added to the "Open with" menu for OBJ, FBX, glTF, PLY and STL files.

To open them with a double click, choose the viewer there
and make it the default.

Press F2 again to remove it, for example before deleting
the viewer. After moving or updating the viewer, press F2
to update it.)";

constexpr const char* OpenWithRemovedText =
R"(Removed from the "Open with" menu.

Press F2 again to add it back.)";

constexpr const char* LicensesText =
R"(This program contains:

ufbx            © 2020 Samuli Raivio                                                                    MIT license
fast_float      © 2021 The fast_float authors                                                           MIT license
cgltf, jsmn     © 2018-2021 Johannes Kuhlmann, © 2010 Serge A. Zaitsev                                  MIT license
meshoptimizer   © 2016-2026 Arseny Kapoulkine                                                           MIT license
OpenGL headers  © 2008-2018 The Khronos Group Inc.                                                      MIT license *
Wayland         © 2008-2013 Kristian Høgsberg, © 2010-2013 Intel Corporation, © 2012-2016 Collabora, Ltd.,
protocols       © 2013 Jasper St. Pierre, © 2013 Rafael Antognolli, © 2014 Jonas Ådahl, © 2015-2017 Red Hat Inc.,
                © 2015-2017 Samsung Electronics Co., Ltd, © 2018 Simon Ser, © 2020 Aleix Pol Gonzalez,
                © 2020 Carlos Garnacho, © 2022 Kenny Levinsen                                           MIT license
GLFW            © 2002-2006 Marcus Geelnard, © 2006-2019 Camilla Löwy                                   zlib license
Go Mono         © 2016 Bigelow & Holmes Inc.                                                            BSD license
* generated from the OpenGL API registry of the Khronos Group, Apache License 2.0

MIT license: Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom
the Software is furnished to do so, subject to the following conditions: The above copyright notice and this permission notice
shall be included in all copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR
IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

zlib license: This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
liable for any damages arising from the use of this software. The terms for redistributing it are in its source code, see
https://www.glfw.org/license.html

BSD license: Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met: Redistributions of source code must retain the above copyright notice, this list of conditions
and the following disclaimer. Redistributions in binary form must reproduce the above copyright notice, this list of conditions
and the following disclaimer in the documentation and/or other materials provided with the distribution. Neither the name of
Google Inc. nor the names of its contributors may be used to endorse or promote products derived from this software without
specific prior written permission.
THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.)";

#endif
