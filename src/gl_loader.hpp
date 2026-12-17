#pragma once

// GLAD1 and GLAD2 generated OpenGL loaders expose different names.
#ifdef DRONE_FPS_GLAD1
#include <glad/glad.h>
using GameGLLoadProc = GLADloadproc;
inline bool loadGameGL(GameGLLoadProc loader) { return gladLoadGLLoader(loader) != 0; }
#else
#include <glad/gl.h>
using GameGLLoadProc = GLADloadfunc;
inline bool loadGameGL(GameGLLoadProc loader) { return gladLoadGL(loader) != 0; }
#endif
