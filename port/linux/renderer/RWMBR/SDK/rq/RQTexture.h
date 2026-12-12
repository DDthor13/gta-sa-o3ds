#pragma once

#include "RQBackendNames.h"

#include <stddef.h>

class RQRenderTarget;
class RQTexture;

enum RQTextureFormat
{
    TF_RGBA_8888,
    TF_RGB_888,
    TF_RGB_565,
    TF_RGBA_5551,
    TF_RGBA_4444,
    TF_L_8,
    TF_LA_88,
    TF_DXT1,
    TF_DXT1A,
    TF_DXT3,
    TF_DXT5,
    TF_ATC_NoAlpha,
    TF_ATC_InterpAlpha,
    TF_ATC_ExplicitAlpha,
    TF_PVR_2BPP_RGB,
    TF_PVR_2BPP_RGBA,
    TF_PVR_4BPP_RGB,
    TF_PVR_4BPP_RGBA,
    TF_ETC1,
};

enum RQWrapMode
{
    WM_Repeat,
    WM_Clamp,
};

enum RQMipMode
{
    MM_None,
    MM_NearestLinear,
    MM_LinearLinear,
};

enum RQAnisoMode
{
    AM_Normal,
    AM_High,
};

class RQTexture
{
protected:
    unsigned int width;
    unsigned int height;
    bool hasMips;
    RQTextureFormat format;
    RQWrapMode xWrap;
    RQWrapMode yWrap;
    RQMipMode mipMode;
    RQAnisoMode anisoMode;
    RQRenderTarget *target;
    static RQTexture *selected[4];
    RQTexture(RQTextureFormat f, unsigned int w, unsigned int h, bool mips)
        : width(w),
          height(h),
          hasMips(mips),
          format(f),
          target(NULL)
    {
        // assigned in the body: the original's line table has the initialisers on the constructor's line (65) and
        // these from line 67 (arm64 stores the four as one 16-byte constant)
        xWrap = WM_Clamp;
        yWrap = WM_Clamp;
        mipMode = MM_None;
        anisoMode = AM_Normal;
    }
public:
    virtual ~RQTexture() {}  // vtable 0
    unsigned int GetWidth() const { return width; }
    unsigned int GetHeight() const { return height; }
    bool HasMips() const { return hasMips; }
    RQTextureFormat GetFormat() const { return format; }
    RQWrapMode GetWrapX() const;
    RQWrapMode GetWrapY() const;
    RQMipMode GetMipMode() const;
    bool IsSelected() const;
    void GetMipDimensions(unsigned int mipLevel, int &x, int &y) const;
    unsigned int GetMipSize(unsigned int mipLevel) const;
    unsigned int GetNumComponents() const;
    static RQTexture *GetSelected(unsigned int index) { return selected[index]; }
    virtual void SetAniso(RQAnisoMode withAniso);  // vtable 2
    virtual void SetWrap(RQWrapMode x, RQWrapMode y);  // vtable 3
    virtual void SetMipMode(RQMipMode mode);  // vtable 4
    static unsigned int GetTextureSize(unsigned int w, unsigned int h, RQTextureFormat format);
    static unsigned int GetMipOffset(unsigned int w, unsigned int h, RQTextureFormat format, unsigned int forMip);
    static void ConvertToRaw32(unsigned char *rawData, unsigned char *srcData, unsigned int w, unsigned int h,
                               RQTextureFormat format);
    static void ConvertToRaw16(unsigned char *rawData, unsigned char *srcData, unsigned int w, unsigned int h,
                               RQTextureFormat format);
    static RQTexture *RQ_BACKEND_MEMBER(Create)(RQTextureFormat f, unsigned int w, unsigned int h, bool mips);
    static void RQ_BACKEND_MEMBER(Delete)(RQTexture *toDelete);
    // PC: the back buffer's rectangle into the texture's top mip, as glBlitFramebuffer's arguments (see
    // PortRendererBlitFromBackBuffer); only when PortRendererCanBlit()
    static void RQ_BACKEND_MEMBER(CopyFromBackBuffer)(RQTexture *toTexture, const int rect[8]);
    virtual void UploadMip(unsigned int, const void *) = 0;  // vtable 5
    virtual void Select(unsigned int) = 0;  // vtable 6
};
