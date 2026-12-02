#include "renderer/GlLoader.hpp"

#include <SDL2/SDL.h>
#include <iostream>

namespace game::gl {

PFNGLCREATESHADERPROC             CreateShader            = nullptr;
PFNGLSHADERSOURCEPROC             ShaderSource            = nullptr;
PFNGLCOMPILESHADERPROC            CompileShader           = nullptr;
PFNGLGETSHADERIVPROC              GetShaderiv             = nullptr;
PFNGLGETSHADERINFOLOGPROC         GetShaderInfoLog        = nullptr;
PFNGLDELETESHADERPROC             DeleteShader            = nullptr;
PFNGLCREATEPROGRAMPROC            CreateProgram           = nullptr;
PFNGLATTACHSHADERPROC             AttachShader            = nullptr;
PFNGLLINKPROGRAMPROC              LinkProgram             = nullptr;
PFNGLGETPROGRAMIVPROC             GetProgramiv            = nullptr;
PFNGLGETPROGRAMINFOLOGPROC        GetProgramInfoLog       = nullptr;
PFNGLDELETEPROGRAMPROC            DeleteProgram           = nullptr;
PFNGLUSEPROGRAMPROC               UseProgram              = nullptr;
PFNGLGETUNIFORMLOCATIONPROC       GetUniformLocation      = nullptr;
PFNGLUNIFORMMATRIX4FVPROC         UniformMatrix4fv        = nullptr;
PFNGLUNIFORM4FPROC                Uniform4f               = nullptr;
PFNGLUNIFORM3FPROC                Uniform3f               = nullptr;
PFNGLUNIFORM1IPROC                Uniform1i               = nullptr;
PFNGLGENVERTEXARRAYSPROC          GenVertexArrays         = nullptr;
PFNGLBINDVERTEXARRAYPROC          BindVertexArray         = nullptr;
PFNGLDELETEVERTEXARRAYSPROC       DeleteVertexArrays      = nullptr;
PFNGLGENBUFFERSPROC               GenBuffers              = nullptr;
PFNGLBINDBUFFERPROC               BindBuffer              = nullptr;
PFNGLBUFFERDATAPROC               BufferData              = nullptr;
PFNGLDELETEBUFFERSPROC            DeleteBuffers           = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC  EnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC      VertexAttribPointer     = nullptr;

bool loadFunctions() {
    bool ok = true;
    auto load = [&](auto& fn, const char* name) {
        void* p = SDL_GL_GetProcAddress(name);
        if (!p) {
            std::cerr << "[GlLoader] Missing OpenGL function: " << name << "\n";
            ok = false;
        }
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(p);
    };

    load(CreateShader,            "glCreateShader");
    load(ShaderSource,            "glShaderSource");
    load(CompileShader,           "glCompileShader");
    load(GetShaderiv,             "glGetShaderiv");
    load(GetShaderInfoLog,        "glGetShaderInfoLog");
    load(DeleteShader,            "glDeleteShader");
    load(CreateProgram,           "glCreateProgram");
    load(AttachShader,            "glAttachShader");
    load(LinkProgram,             "glLinkProgram");
    load(GetProgramiv,            "glGetProgramiv");
    load(GetProgramInfoLog,       "glGetProgramInfoLog");
    load(DeleteProgram,           "glDeleteProgram");
    load(UseProgram,              "glUseProgram");
    load(GetUniformLocation,      "glGetUniformLocation");
    load(UniformMatrix4fv,        "glUniformMatrix4fv");
    load(Uniform4f,               "glUniform4f");
    load(Uniform3f,               "glUniform3f");
    load(Uniform1i,               "glUniform1i");
    load(GenVertexArrays,         "glGenVertexArrays");
    load(BindVertexArray,         "glBindVertexArray");
    load(DeleteVertexArrays,      "glDeleteVertexArrays");
    load(GenBuffers,              "glGenBuffers");
    load(BindBuffer,              "glBindBuffer");
    load(BufferData,              "glBufferData");
    load(DeleteBuffers,           "glDeleteBuffers");
    load(EnableVertexAttribArray, "glEnableVertexAttribArray");
    load(VertexAttribPointer,     "glVertexAttribPointer");

    return ok;
}

} // namespace game::gl

