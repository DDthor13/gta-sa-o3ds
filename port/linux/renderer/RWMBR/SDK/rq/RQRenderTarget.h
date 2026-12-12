#pragma once

#include "RQBackendNames.h"

#include <stddef.h>

#include "RQTexture.h"

class RQRenderTarget;
class RQTexture;

enum RQTargetColorType
{
    TCT_RGB_565,
    TCT_RGBA_8888,
};

enum RQTargetDepthType
{
    TDT_None,
    TDT_LowAcc,
    TDT_HighAcc,
};

class RQRenderTarget
{
public:
    static RQRenderTarget *selected;

protected:
    RQTexture *targetTexture;
    RQTargetColorType colorType;
    RQTargetDepthType depthType;
    RQRenderTarget *sharedDepth;
    RQRenderTarget(RQTargetColorType cType, RQTargetDepthType dType)
        : colorType(cType),
          depthType(dType),
          sharedDepth(NULL)
    {
    }
public:
    unsigned int GetWidth() const { return targetTexture->GetWidth(); }
    unsigned int GetHeight() const { return targetTexture->GetHeight(); }
    RQTextureFormat GetTextureFormat() const;
    RQTexture *GetTexture() { return targetTexture; }
    bool HasDepth() const;
    RQTargetColorType GetColorType() const { return colorType; }
    RQTargetDepthType GetDepthType() const { return depthType; }
    RQRenderTarget *GetSharedDepth() const { return sharedDepth; }
    static RQRenderTarget *GetSelectedTarget() { return selected; }
    static RQRenderTarget *RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                  RQTargetDepthType depthType);
    static RQRenderTarget *RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                  RQRenderTarget *sharedDepth);
    static void RQ_BACKEND_MEMBER(Select)(RQRenderTarget *toSelect, bool force);
    static void Viewport(int x, int y, unsigned int width, unsigned int height);
    static void Clear(unsigned int flags, float *color, float depth, int stencil);
    static void RQ_BACKEND_MEMBER(Delete)(RQRenderTarget *toDelete);
};
