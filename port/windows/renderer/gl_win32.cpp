// written by tools/windowsrender.py from GLES2/gl2.h (#4688): GL ES 2's functions on a desktop GL context
#include <GLES2/gl2.h>
#include <stdlib.h>
#include <string.h>

void *PortWindowGLGetProcAddress(const char *name);

namespace {
template <typename Function> Function Look(Function &cached, const char *name)
{
    if (!cached)
        cached = (Function)PortWindowGLGetProcAddress(name);
    return cached;
}
}  // namespace

extern "C" {
void GL_APIENTRY glActiveTexture(GLenum texture)
{
    static void(GL_APIENTRY * function)(GLenum texture);
    Look(function, "glActiveTexture")(texture);
}
void GL_APIENTRY glAttachShader(GLuint program, GLuint shader)
{
    static void(GL_APIENTRY * function)(GLuint program, GLuint shader);
    Look(function, "glAttachShader")(program, shader);
}
void GL_APIENTRY glBindAttribLocation(GLuint program, GLuint index, const GLchar *name)
{
    static void(GL_APIENTRY * function)(GLuint program, GLuint index, const GLchar *name);
    Look(function, "glBindAttribLocation")(program, index, name);
}
void GL_APIENTRY glBindBuffer(GLenum target, GLuint buffer)
{
    static void(GL_APIENTRY * function)(GLenum target, GLuint buffer);
    Look(function, "glBindBuffer")(target, buffer);
}
void GL_APIENTRY glBindFramebuffer(GLenum target, GLuint framebuffer)
{
    static void(GL_APIENTRY * function)(GLenum target, GLuint framebuffer);
    Look(function, "glBindFramebuffer")(target, framebuffer);
}
void GL_APIENTRY glBindRenderbuffer(GLenum target, GLuint renderbuffer)
{
    static void(GL_APIENTRY * function)(GLenum target, GLuint renderbuffer);
    Look(function, "glBindRenderbuffer")(target, renderbuffer);
}
void GL_APIENTRY glBindTexture(GLenum target, GLuint texture)
{
    static void(GL_APIENTRY * function)(GLenum target, GLuint texture);
    Look(function, "glBindTexture")(target, texture);
}
void GL_APIENTRY glBlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)
{
    static void(GL_APIENTRY * function)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
    Look(function, "glBlendColor")(red, green, blue, alpha);
}
void GL_APIENTRY glBlendEquation(GLenum mode)
{
    static void(GL_APIENTRY * function)(GLenum mode);
    Look(function, "glBlendEquation")(mode);
}
void GL_APIENTRY glBlendEquationSeparate(GLenum modeRGB, GLenum modeAlpha)
{
    static void(GL_APIENTRY * function)(GLenum modeRGB, GLenum modeAlpha);
    Look(function, "glBlendEquationSeparate")(modeRGB, modeAlpha);
}
void GL_APIENTRY glBlendFunc(GLenum sfactor, GLenum dfactor)
{
    static void(GL_APIENTRY * function)(GLenum sfactor, GLenum dfactor);
    Look(function, "glBlendFunc")(sfactor, dfactor);
}
void GL_APIENTRY glBlendFuncSeparate(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha)
{
    static void(GL_APIENTRY * function)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha);
    Look(function, "glBlendFuncSeparate")(sfactorRGB, dfactorRGB, sfactorAlpha, dfactorAlpha);
}
void GL_APIENTRY glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    static void(GL_APIENTRY * function)(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
    Look(function, "glBufferData")(target, size, data, usage);
}
void GL_APIENTRY glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    static void(GL_APIENTRY * function)(GLenum target, GLintptr offset, GLsizeiptr size, const void *data);
    Look(function, "glBufferSubData")(target, offset, size, data);
}
GLenum GL_APIENTRY glCheckFramebufferStatus(GLenum target)
{
    static GLenum(GL_APIENTRY * function)(GLenum target);
    return Look(function, "glCheckFramebufferStatus")(target);
}
void GL_APIENTRY glClear(GLbitfield mask)
{
    static void(GL_APIENTRY * function)(GLbitfield mask);
    Look(function, "glClear")(mask);
}
void GL_APIENTRY glClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)
{
    static void(GL_APIENTRY * function)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
    Look(function, "glClearColor")(red, green, blue, alpha);
}
void GL_APIENTRY glClearDepthf(GLfloat d)
{
    static void(GL_APIENTRY * function)(GLfloat d);
    Look(function, "glClearDepthf")(d);
}
void GL_APIENTRY glClearStencil(GLint s)
{
    static void(GL_APIENTRY * function)(GLint s);
    Look(function, "glClearStencil")(s);
}
void GL_APIENTRY glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha)
{
    static void(GL_APIENTRY * function)(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha);
    Look(function, "glColorMask")(red, green, blue, alpha);
}
void GL_APIENTRY glCompileShader(GLuint shader)
{
    static void(GL_APIENTRY * function)(GLuint shader);
    Look(function, "glCompileShader")(shader);
}
void GL_APIENTRY glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data);
    Look(function, "glCompressedTexImage2D")(target, level, internalformat, width, height, border, imageSize, data);
}
void GL_APIENTRY glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data);
    Look(function, "glCompressedTexSubImage2D")(target, level, xoffset, yoffset, width, height, format, imageSize, data);
}
void GL_APIENTRY glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border);
    Look(function, "glCopyTexImage2D")(target, level, internalformat, x, y, width, height, border);
}
void GL_APIENTRY glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height);
    Look(function, "glCopyTexSubImage2D")(target, level, xoffset, yoffset, x, y, width, height);
}
GLuint GL_APIENTRY glCreateProgram(void)
{
    static GLuint(GL_APIENTRY * function)(void);
    return Look(function, "glCreateProgram")();
}
GLuint GL_APIENTRY glCreateShader(GLenum type)
{
    static GLuint(GL_APIENTRY * function)(GLenum type);
    return Look(function, "glCreateShader")(type);
}
void GL_APIENTRY glCullFace(GLenum mode)
{
    static void(GL_APIENTRY * function)(GLenum mode);
    Look(function, "glCullFace")(mode);
}
void GL_APIENTRY glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, const GLuint *buffers);
    Look(function, "glDeleteBuffers")(n, buffers);
}
void GL_APIENTRY glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, const GLuint *framebuffers);
    Look(function, "glDeleteFramebuffers")(n, framebuffers);
}
void GL_APIENTRY glDeleteProgram(GLuint program)
{
    static void(GL_APIENTRY * function)(GLuint program);
    Look(function, "glDeleteProgram")(program);
}
void GL_APIENTRY glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, const GLuint *renderbuffers);
    Look(function, "glDeleteRenderbuffers")(n, renderbuffers);
}
void GL_APIENTRY glDeleteShader(GLuint shader)
{
    static void(GL_APIENTRY * function)(GLuint shader);
    Look(function, "glDeleteShader")(shader);
}
void GL_APIENTRY glDeleteTextures(GLsizei n, const GLuint *textures)
{
    static void(GL_APIENTRY * function)(GLsizei n, const GLuint *textures);
    Look(function, "glDeleteTextures")(n, textures);
}
void GL_APIENTRY glDepthFunc(GLenum func)
{
    static void(GL_APIENTRY * function)(GLenum func);
    Look(function, "glDepthFunc")(func);
}
void GL_APIENTRY glDepthMask(GLboolean flag)
{
    static void(GL_APIENTRY * function)(GLboolean flag);
    Look(function, "glDepthMask")(flag);
}
void GL_APIENTRY glDepthRangef(GLfloat n, GLfloat f)
{
    static void(GL_APIENTRY * function)(GLfloat n, GLfloat f);
    Look(function, "glDepthRangef")(n, f);
}
void GL_APIENTRY glDetachShader(GLuint program, GLuint shader)
{
    static void(GL_APIENTRY * function)(GLuint program, GLuint shader);
    Look(function, "glDetachShader")(program, shader);
}
void GL_APIENTRY glDisable(GLenum cap)
{
    static void(GL_APIENTRY * function)(GLenum cap);
    Look(function, "glDisable")(cap);
}
void GL_APIENTRY glDisableVertexAttribArray(GLuint index)
{
    static void(GL_APIENTRY * function)(GLuint index);
    Look(function, "glDisableVertexAttribArray")(index);
}
void GL_APIENTRY glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    static void(GL_APIENTRY * function)(GLenum mode, GLint first, GLsizei count);
    Look(function, "glDrawArrays")(mode, first, count);
}
void GL_APIENTRY glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    static void(GL_APIENTRY * function)(GLenum mode, GLsizei count, GLenum type, const void *indices);
    Look(function, "glDrawElements")(mode, count, type, indices);
}
void GL_APIENTRY glEnable(GLenum cap)
{
    static void(GL_APIENTRY * function)(GLenum cap);
    Look(function, "glEnable")(cap);
}
void GL_APIENTRY glEnableVertexAttribArray(GLuint index)
{
    static void(GL_APIENTRY * function)(GLuint index);
    Look(function, "glEnableVertexAttribArray")(index);
}
void GL_APIENTRY glFinish(void)
{
    static void(GL_APIENTRY * function)(void);
    Look(function, "glFinish")();
}
void GL_APIENTRY glFlush(void)
{
    static void(GL_APIENTRY * function)(void);
    Look(function, "glFlush")();
}
void GL_APIENTRY glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer);
    Look(function, "glFramebufferRenderbuffer")(target, attachment, renderbuffertarget, renderbuffer);
}
void GL_APIENTRY glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
    Look(function, "glFramebufferTexture2D")(target, attachment, textarget, texture, level);
}
void GL_APIENTRY glFrontFace(GLenum mode)
{
    static void(GL_APIENTRY * function)(GLenum mode);
    Look(function, "glFrontFace")(mode);
}
void GL_APIENTRY glGenBuffers(GLsizei n, GLuint *buffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, GLuint *buffers);
    Look(function, "glGenBuffers")(n, buffers);
}
void GL_APIENTRY glGenerateMipmap(GLenum target)
{
    static void(GL_APIENTRY * function)(GLenum target);
    Look(function, "glGenerateMipmap")(target);
}
void GL_APIENTRY glGenFramebuffers(GLsizei n, GLuint *framebuffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, GLuint *framebuffers);
    Look(function, "glGenFramebuffers")(n, framebuffers);
}
void GL_APIENTRY glGenRenderbuffers(GLsizei n, GLuint *renderbuffers)
{
    static void(GL_APIENTRY * function)(GLsizei n, GLuint *renderbuffers);
    Look(function, "glGenRenderbuffers")(n, renderbuffers);
}
void GL_APIENTRY glGenTextures(GLsizei n, GLuint *textures)
{
    static void(GL_APIENTRY * function)(GLsizei n, GLuint *textures);
    Look(function, "glGenTextures")(n, textures);
}
void GL_APIENTRY glGetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name)
{
    static void(GL_APIENTRY * function)(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name);
    Look(function, "glGetActiveAttrib")(program, index, bufSize, length, size, type, name);
}
void GL_APIENTRY glGetActiveUniform(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name)
{
    static void(GL_APIENTRY * function)(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name);
    Look(function, "glGetActiveUniform")(program, index, bufSize, length, size, type, name);
}
void GL_APIENTRY glGetAttachedShaders(GLuint program, GLsizei maxCount, GLsizei *count, GLuint *shaders)
{
    static void(GL_APIENTRY * function)(GLuint program, GLsizei maxCount, GLsizei *count, GLuint *shaders);
    Look(function, "glGetAttachedShaders")(program, maxCount, count, shaders);
}
GLint GL_APIENTRY glGetAttribLocation(GLuint program, const GLchar *name)
{
    static GLint(GL_APIENTRY * function)(GLuint program, const GLchar *name);
    return Look(function, "glGetAttribLocation")(program, name);
}
void GL_APIENTRY glGetBooleanv(GLenum pname, GLboolean *data)
{
    static void(GL_APIENTRY * function)(GLenum pname, GLboolean *data);
    Look(function, "glGetBooleanv")(pname, data);
}
void GL_APIENTRY glGetBufferParameteriv(GLenum target, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLint *params);
    Look(function, "glGetBufferParameteriv")(target, pname, params);
}
GLenum GL_APIENTRY glGetError(void)
{
    static GLenum(GL_APIENTRY * function)(void);
    return Look(function, "glGetError")();
}
void GL_APIENTRY glGetFloatv(GLenum pname, GLfloat *data)
{
    static void(GL_APIENTRY * function)(GLenum pname, GLfloat *data);
    Look(function, "glGetFloatv")(pname, data);
}
void GL_APIENTRY glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum attachment, GLenum pname, GLint *params);
    Look(function, "glGetFramebufferAttachmentParameteriv")(target, attachment, pname, params);
}
void GL_APIENTRY glGetIntegerv(GLenum pname, GLint *data)
{
    static void(GL_APIENTRY * function)(GLenum pname, GLint *data);
    Look(function, "glGetIntegerv")(pname, data);
}
void GL_APIENTRY glGetProgramiv(GLuint program, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLuint program, GLenum pname, GLint *params);
    Look(function, "glGetProgramiv")(program, pname, params);
}
void GL_APIENTRY glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog)
{
    static void(GL_APIENTRY * function)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
    Look(function, "glGetProgramInfoLog")(program, bufSize, length, infoLog);
}
void GL_APIENTRY glGetRenderbufferParameteriv(GLenum target, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLint *params);
    Look(function, "glGetRenderbufferParameteriv")(target, pname, params);
}
void GL_APIENTRY glGetShaderiv(GLuint shader, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLuint shader, GLenum pname, GLint *params);
    Look(function, "glGetShaderiv")(shader, pname, params);
}
void GL_APIENTRY glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog)
{
    static void(GL_APIENTRY * function)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
    Look(function, "glGetShaderInfoLog")(shader, bufSize, length, infoLog);
}
void GL_APIENTRY glGetShaderPrecisionFormat(GLenum shadertype, GLenum precisiontype, GLint *range, GLint *precision)
{
    static void(GL_APIENTRY * function)(GLenum shadertype, GLenum precisiontype, GLint *range, GLint *precision);
    Look(function, "glGetShaderPrecisionFormat")(shadertype, precisiontype, range, precision);
}
void GL_APIENTRY glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *source)
{
    static void(GL_APIENTRY * function)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *source);
    Look(function, "glGetShaderSource")(shader, bufSize, length, source);
}
const GLubyte * GL_APIENTRY glGetString(GLenum name)
{
    static const GLubyte *(GL_APIENTRY * function)(GLenum name);
    return Look(function, "glGetString")(name);
}
void GL_APIENTRY glGetTexParameterfv(GLenum target, GLenum pname, GLfloat *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLfloat *params);
    Look(function, "glGetTexParameterfv")(target, pname, params);
}
void GL_APIENTRY glGetTexParameteriv(GLenum target, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLint *params);
    Look(function, "glGetTexParameteriv")(target, pname, params);
}
void GL_APIENTRY glGetUniformfv(GLuint program, GLint location, GLfloat *params)
{
    static void(GL_APIENTRY * function)(GLuint program, GLint location, GLfloat *params);
    Look(function, "glGetUniformfv")(program, location, params);
}
void GL_APIENTRY glGetUniformiv(GLuint program, GLint location, GLint *params)
{
    static void(GL_APIENTRY * function)(GLuint program, GLint location, GLint *params);
    Look(function, "glGetUniformiv")(program, location, params);
}
GLint GL_APIENTRY glGetUniformLocation(GLuint program, const GLchar *name)
{
    static GLint(GL_APIENTRY * function)(GLuint program, const GLchar *name);
    return Look(function, "glGetUniformLocation")(program, name);
}
void GL_APIENTRY glGetVertexAttribfv(GLuint index, GLenum pname, GLfloat *params)
{
    static void(GL_APIENTRY * function)(GLuint index, GLenum pname, GLfloat *params);
    Look(function, "glGetVertexAttribfv")(index, pname, params);
}
void GL_APIENTRY glGetVertexAttribiv(GLuint index, GLenum pname, GLint *params)
{
    static void(GL_APIENTRY * function)(GLuint index, GLenum pname, GLint *params);
    Look(function, "glGetVertexAttribiv")(index, pname, params);
}
void GL_APIENTRY glGetVertexAttribPointerv(GLuint index, GLenum pname, void **pointer)
{
    static void(GL_APIENTRY * function)(GLuint index, GLenum pname, void **pointer);
    Look(function, "glGetVertexAttribPointerv")(index, pname, pointer);
}
void GL_APIENTRY glHint(GLenum target, GLenum mode)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum mode);
    Look(function, "glHint")(target, mode);
}
GLboolean GL_APIENTRY glIsBuffer(GLuint buffer)
{
    static GLboolean(GL_APIENTRY * function)(GLuint buffer);
    return Look(function, "glIsBuffer")(buffer);
}
GLboolean GL_APIENTRY glIsEnabled(GLenum cap)
{
    static GLboolean(GL_APIENTRY * function)(GLenum cap);
    return Look(function, "glIsEnabled")(cap);
}
GLboolean GL_APIENTRY glIsFramebuffer(GLuint framebuffer)
{
    static GLboolean(GL_APIENTRY * function)(GLuint framebuffer);
    return Look(function, "glIsFramebuffer")(framebuffer);
}
GLboolean GL_APIENTRY glIsProgram(GLuint program)
{
    static GLboolean(GL_APIENTRY * function)(GLuint program);
    return Look(function, "glIsProgram")(program);
}
GLboolean GL_APIENTRY glIsRenderbuffer(GLuint renderbuffer)
{
    static GLboolean(GL_APIENTRY * function)(GLuint renderbuffer);
    return Look(function, "glIsRenderbuffer")(renderbuffer);
}
GLboolean GL_APIENTRY glIsShader(GLuint shader)
{
    static GLboolean(GL_APIENTRY * function)(GLuint shader);
    return Look(function, "glIsShader")(shader);
}
GLboolean GL_APIENTRY glIsTexture(GLuint texture)
{
    static GLboolean(GL_APIENTRY * function)(GLuint texture);
    return Look(function, "glIsTexture")(texture);
}
void GL_APIENTRY glLineWidth(GLfloat width)
{
    static void(GL_APIENTRY * function)(GLfloat width);
    Look(function, "glLineWidth")(width);
}
void GL_APIENTRY glLinkProgram(GLuint program)
{
    static void(GL_APIENTRY * function)(GLuint program);
    Look(function, "glLinkProgram")(program);
}
void GL_APIENTRY glPixelStorei(GLenum pname, GLint param)
{
    static void(GL_APIENTRY * function)(GLenum pname, GLint param);
    Look(function, "glPixelStorei")(pname, param);
}
void GL_APIENTRY glPolygonOffset(GLfloat factor, GLfloat units)
{
    static void(GL_APIENTRY * function)(GLfloat factor, GLfloat units);
    Look(function, "glPolygonOffset")(factor, units);
}
void GL_APIENTRY glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels)
{
    static void(GL_APIENTRY * function)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels);
    Look(function, "glReadPixels")(x, y, width, height, format, type, pixels);
}
void GL_APIENTRY glReleaseShaderCompiler(void)
{
    static void(GL_APIENTRY * function)(void);
    Look(function, "glReleaseShaderCompiler")();
}
void GL_APIENTRY glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum internalformat, GLsizei width, GLsizei height);
    Look(function, "glRenderbufferStorage")(target, internalformat, width, height);
}
void GL_APIENTRY glSampleCoverage(GLfloat value, GLboolean invert)
{
    static void(GL_APIENTRY * function)(GLfloat value, GLboolean invert);
    Look(function, "glSampleCoverage")(value, invert);
}
void GL_APIENTRY glScissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
    static void(GL_APIENTRY * function)(GLint x, GLint y, GLsizei width, GLsizei height);
    Look(function, "glScissor")(x, y, width, height);
}
void GL_APIENTRY glShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryFormat, const void *binary, GLsizei length)
{
    static void(GL_APIENTRY * function)(GLsizei count, const GLuint *shaders, GLenum binaryFormat, const void *binary, GLsizei length);
    Look(function, "glShaderBinary")(count, shaders, binaryFormat, binary, length);
}
void GL_APIENTRY glShaderSource(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length)
{
    static void(GL_APIENTRY * function)(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length);
    if (count == 1 && string[0] && strncmp(string[0], "#version", 8) != 0) {
        int size = length && length[0] >= 0 ? length[0] : (int)strlen(string[0]);
        char *source = (char *)malloc(size + 14);
        memcpy(source, "#version 100\n", 13);
        memcpy(source + 13, string[0], size);
        source[13 + size] = '\0';
        const GLchar *sources[1] = {source};
        Look(function, "glShaderSource")(shader, 1, sources, NULL);
        free(source);
        return;
    }
    Look(function, "glShaderSource")(shader, count, string, length);
}
void GL_APIENTRY glStencilFunc(GLenum func, GLint ref, GLuint mask)
{
    static void(GL_APIENTRY * function)(GLenum func, GLint ref, GLuint mask);
    Look(function, "glStencilFunc")(func, ref, mask);
}
void GL_APIENTRY glStencilFuncSeparate(GLenum face, GLenum func, GLint ref, GLuint mask)
{
    static void(GL_APIENTRY * function)(GLenum face, GLenum func, GLint ref, GLuint mask);
    Look(function, "glStencilFuncSeparate")(face, func, ref, mask);
}
void GL_APIENTRY glStencilMask(GLuint mask)
{
    static void(GL_APIENTRY * function)(GLuint mask);
    Look(function, "glStencilMask")(mask);
}
void GL_APIENTRY glStencilMaskSeparate(GLenum face, GLuint mask)
{
    static void(GL_APIENTRY * function)(GLenum face, GLuint mask);
    Look(function, "glStencilMaskSeparate")(face, mask);
}
void GL_APIENTRY glStencilOp(GLenum fail, GLenum zfail, GLenum zpass)
{
    static void(GL_APIENTRY * function)(GLenum fail, GLenum zfail, GLenum zpass);
    Look(function, "glStencilOp")(fail, zfail, zpass);
}
void GL_APIENTRY glStencilOpSeparate(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass)
{
    static void(GL_APIENTRY * function)(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass);
    Look(function, "glStencilOpSeparate")(face, sfail, dpfail, dppass);
}
void GL_APIENTRY glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels);
    Look(function, "glTexImage2D")(target, level, internalformat, width, height, border, format, type, pixels);
}
void GL_APIENTRY glTexParameterf(GLenum target, GLenum pname, GLfloat param)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLfloat param);
    Look(function, "glTexParameterf")(target, pname, param);
}
void GL_APIENTRY glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, const GLfloat *params);
    Look(function, "glTexParameterfv")(target, pname, params);
}
void GL_APIENTRY glTexParameteri(GLenum target, GLenum pname, GLint param)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, GLint param);
    Look(function, "glTexParameteri")(target, pname, param);
}
void GL_APIENTRY glTexParameteriv(GLenum target, GLenum pname, const GLint *params)
{
    static void(GL_APIENTRY * function)(GLenum target, GLenum pname, const GLint *params);
    Look(function, "glTexParameteriv")(target, pname, params);
}
void GL_APIENTRY glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels)
{
    static void(GL_APIENTRY * function)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
    Look(function, "glTexSubImage2D")(target, level, xoffset, yoffset, width, height, format, type, pixels);
}
void GL_APIENTRY glUniform1f(GLint location, GLfloat v0)
{
    static void(GL_APIENTRY * function)(GLint location, GLfloat v0);
    Look(function, "glUniform1f")(location, v0);
}
void GL_APIENTRY glUniform1fv(GLint location, GLsizei count, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLfloat *value);
    Look(function, "glUniform1fv")(location, count, value);
}
void GL_APIENTRY glUniform1i(GLint location, GLint v0)
{
    static void(GL_APIENTRY * function)(GLint location, GLint v0);
    Look(function, "glUniform1i")(location, v0);
}
void GL_APIENTRY glUniform1iv(GLint location, GLsizei count, const GLint *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLint *value);
    Look(function, "glUniform1iv")(location, count, value);
}
void GL_APIENTRY glUniform2f(GLint location, GLfloat v0, GLfloat v1)
{
    static void(GL_APIENTRY * function)(GLint location, GLfloat v0, GLfloat v1);
    Look(function, "glUniform2f")(location, v0, v1);
}
void GL_APIENTRY glUniform2fv(GLint location, GLsizei count, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLfloat *value);
    Look(function, "glUniform2fv")(location, count, value);
}
void GL_APIENTRY glUniform2i(GLint location, GLint v0, GLint v1)
{
    static void(GL_APIENTRY * function)(GLint location, GLint v0, GLint v1);
    Look(function, "glUniform2i")(location, v0, v1);
}
void GL_APIENTRY glUniform2iv(GLint location, GLsizei count, const GLint *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLint *value);
    Look(function, "glUniform2iv")(location, count, value);
}
void GL_APIENTRY glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2)
{
    static void(GL_APIENTRY * function)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
    Look(function, "glUniform3f")(location, v0, v1, v2);
}
void GL_APIENTRY glUniform3fv(GLint location, GLsizei count, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLfloat *value);
    Look(function, "glUniform3fv")(location, count, value);
}
void GL_APIENTRY glUniform3i(GLint location, GLint v0, GLint v1, GLint v2)
{
    static void(GL_APIENTRY * function)(GLint location, GLint v0, GLint v1, GLint v2);
    Look(function, "glUniform3i")(location, v0, v1, v2);
}
void GL_APIENTRY glUniform3iv(GLint location, GLsizei count, const GLint *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLint *value);
    Look(function, "glUniform3iv")(location, count, value);
}
void GL_APIENTRY glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)
{
    static void(GL_APIENTRY * function)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
    Look(function, "glUniform4f")(location, v0, v1, v2, v3);
}
void GL_APIENTRY glUniform4fv(GLint location, GLsizei count, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLfloat *value);
    Look(function, "glUniform4fv")(location, count, value);
}
void GL_APIENTRY glUniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3)
{
    static void(GL_APIENTRY * function)(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
    Look(function, "glUniform4i")(location, v0, v1, v2, v3);
}
void GL_APIENTRY glUniform4iv(GLint location, GLsizei count, const GLint *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, const GLint *value);
    Look(function, "glUniform4iv")(location, count, value);
}
void GL_APIENTRY glUniformMatrix2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
    Look(function, "glUniformMatrix2fv")(location, count, transpose, value);
}
void GL_APIENTRY glUniformMatrix3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
    Look(function, "glUniformMatrix3fv")(location, count, transpose, value);
}
void GL_APIENTRY glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)
{
    static void(GL_APIENTRY * function)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
    Look(function, "glUniformMatrix4fv")(location, count, transpose, value);
}
void GL_APIENTRY glUseProgram(GLuint program)
{
    static void(GL_APIENTRY * function)(GLuint program);
    Look(function, "glUseProgram")(program);
}
void GL_APIENTRY glValidateProgram(GLuint program)
{
    static void(GL_APIENTRY * function)(GLuint program);
    Look(function, "glValidateProgram")(program);
}
void GL_APIENTRY glVertexAttrib1f(GLuint index, GLfloat x)
{
    static void(GL_APIENTRY * function)(GLuint index, GLfloat x);
    Look(function, "glVertexAttrib1f")(index, x);
}
void GL_APIENTRY glVertexAttrib1fv(GLuint index, const GLfloat *v)
{
    static void(GL_APIENTRY * function)(GLuint index, const GLfloat *v);
    Look(function, "glVertexAttrib1fv")(index, v);
}
void GL_APIENTRY glVertexAttrib2f(GLuint index, GLfloat x, GLfloat y)
{
    static void(GL_APIENTRY * function)(GLuint index, GLfloat x, GLfloat y);
    Look(function, "glVertexAttrib2f")(index, x, y);
}
void GL_APIENTRY glVertexAttrib2fv(GLuint index, const GLfloat *v)
{
    static void(GL_APIENTRY * function)(GLuint index, const GLfloat *v);
    Look(function, "glVertexAttrib2fv")(index, v);
}
void GL_APIENTRY glVertexAttrib3f(GLuint index, GLfloat x, GLfloat y, GLfloat z)
{
    static void(GL_APIENTRY * function)(GLuint index, GLfloat x, GLfloat y, GLfloat z);
    Look(function, "glVertexAttrib3f")(index, x, y, z);
}
void GL_APIENTRY glVertexAttrib3fv(GLuint index, const GLfloat *v)
{
    static void(GL_APIENTRY * function)(GLuint index, const GLfloat *v);
    Look(function, "glVertexAttrib3fv")(index, v);
}
void GL_APIENTRY glVertexAttrib4f(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    static void(GL_APIENTRY * function)(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
    Look(function, "glVertexAttrib4f")(index, x, y, z, w);
}
void GL_APIENTRY glVertexAttrib4fv(GLuint index, const GLfloat *v)
{
    static void(GL_APIENTRY * function)(GLuint index, const GLfloat *v);
    Look(function, "glVertexAttrib4fv")(index, v);
}
void GL_APIENTRY glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)
{
    static void(GL_APIENTRY * function)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer);
    Look(function, "glVertexAttribPointer")(index, size, type, normalized, stride, pointer);
}
void GL_APIENTRY glViewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
    static void(GL_APIENTRY * function)(GLint x, GLint y, GLsizei width, GLsizei height);
    Look(function, "glViewport")(x, y, width, height);
}
}
