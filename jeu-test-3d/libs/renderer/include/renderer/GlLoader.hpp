#pragma once

#include <SDL2/SDL_opengl.h>

namespace game::gl {

extern PFNGLCREATESHADERPROC             CreateShader;
extern PFNGLSHADERSOURCEPROC             ShaderSource;
extern PFNGLCOMPILESHADERPROC            CompileShader;
extern PFNGLGETSHADERIVPROC              GetShaderiv;
extern PFNGLGETSHADERINFOLOGPROC         GetShaderInfoLog;
extern PFNGLDELETESHADERPROC             DeleteShader;
extern PFNGLCREATEPROGRAMPROC            CreateProgram;
extern PFNGLATTACHSHADERPROC             AttachShader;
extern PFNGLLINKPROGRAMPROC              LinkProgram;
extern PFNGLGETPROGRAMIVPROC             GetProgramiv;
extern PFNGLGETPROGRAMINFOLOGPROC        GetProgramInfoLog;
extern PFNGLDELETEPROGRAMPROC            DeleteProgram;
extern PFNGLUSEPROGRAMPROC               UseProgram;
extern PFNGLGETUNIFORMLOCATIONPROC       GetUniformLocation;
extern PFNGLUNIFORMMATRIX4FVPROC         UniformMatrix4fv;
extern PFNGLUNIFORM4FPROC                Uniform4f;
extern PFNGLUNIFORM3FPROC                Uniform3f;
extern PFNGLUNIFORM1IPROC                Uniform1i;
extern PFNGLGENVERTEXARRAYSPROC          GenVertexArrays;
extern PFNGLBINDVERTEXARRAYPROC          BindVertexArray;
extern PFNGLDELETEVERTEXARRAYSPROC       DeleteVertexArrays;
extern PFNGLGENBUFFERSPROC               GenBuffers;
extern PFNGLBINDBUFFERPROC               BindBuffer;
extern PFNGLBUFFERDATAPROC               BufferData;
extern PFNGLDELETEBUFFERSPROC            DeleteBuffers;
extern PFNGLENABLEVERTEXATTRIBARRAYPROC  EnableVertexAttribArray;
extern PFNGLVERTEXATTRIBPOINTERPROC      VertexAttribPointer;

/// Loads required OpenGL 3.3 Core functions via SDL_GL_GetProcAddress (no GLEW needed).
bool loadFunctions();

} // namespace game::gl

