// Partial: declarations are added as decompiled units need them.
#pragma once

#include "stubbedgl.h"

class RQShader;

class EmuShader
{
public:
    static EmuShader *curCustomShader;
    static RQShader *curSelectedShader;
protected:
    RQShader *shader;
    bool ownsShader;
    unsigned int programFlags;
    unsigned int pCodeHash;
    unsigned int vCodeHash;
    EmuShader *nextShader;
    static EmuShader *ShaderCloset[256];
public:
    static void SetCustomShader(EmuShader *with) { curCustomShader = with; }
    static void AssignShader(bool hasNormals);
    static void RecompileShaders();
    EmuShader(const char *, const char *);
    void Select(bool isNewSelection);
    RQShader *GetShader() const { return shader; }
    unsigned int GetFlags() const { return programFlags; }
protected:
    void Recompile();
    static void EvaluateRenderFlags();
    static void ReevaluateLightingFlags(bool hasNormals);
public:
    EmuShader(unsigned int);
    ~EmuShader();

    // not in the DWARF: ImplShader.cpp's free functions use the closet
    friend void InitializeShaderCloset();
    friend GLuint *emu_ShaderListGetList(GLuint *outCount);
    friend void emu_ShaderListCompile(GLuint *buffer, GLuint count);
    friend void emu_ShaderListPrebuild();
    friend void emu_ShutdownShaders();
};
