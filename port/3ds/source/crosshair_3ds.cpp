#include <rwcore.h>

#include "crosshair_3ds.h"

#include "Renderer/sprite2d.h"
#include "RwStuff/handy.h"

namespace {

// Rectangles sent in one draw, as two triangles each.
const int kBatchRects = 16;

RwIm2DVertex s_vertices[kBatchRects * 6];

void SetCorner(RwIm2DVertex *vertex, float x, float y, int shade, int alpha)
{
    RwIm2DVertexSetScreenX(vertex, x);
    RwIm2DVertexSetScreenY(vertex, y);
    RwIm2DVertexSetScreenZ(vertex, CSprite2d::NearScreenZ);
    RwIm2DVertexSetRecipCameraZ(vertex, CSprite2d::RecipNearClip);
    RwIm2DVertexSetU(vertex, 0.0f, CSprite2d::RecipNearClip);
    RwIm2DVertexSetV(vertex, 0.0f, CSprite2d::RecipNearClip);
    RwIm2DVertexSetIntRGBA(vertex, shade, shade, shade, alpha);
}

}  // namespace

bool PortHudDrawCrosshair(float aimX, float aimY, float halfX, float halfY)
{
    // The cells are laid out where the sprite's corners land on the screen.
    float screenX = CSprite2d::ScreenX(aimX);
    float screenY = CSprite2d::ScreenY(aimY);
    PortCrosshairRect rects[PORT_CROSSHAIR_MAX_RECTS];
    int ringCount = 0;
    int count = PortCrosshairLayout(screenX, screenY, CSprite2d::ScreenX(aimX + halfX) - screenX,
                                    CSprite2d::ScreenY(aimY + halfY) - screenY, rects, &ringCount);
    if (!count)
        return false;

    RwBool vertexAlpha = FALSE;
    RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &vertexAlpha);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    for (int first = 0; first < count; first += kBatchRects) {
        int batch = count - first < kBatchRects ? count - first : kBatchRects;
        for (int i = 0; i < batch; i++) {
            const PortCrosshairRect &rect = rects[first + i];
            // The ring is the sight's translucent black, the marks its opaque white.
            int shade = first + i < ringCount ? 0 : 255;
            int alpha = first + i < ringCount ? PORT_CROSSHAIR_RING_ALPHA : 255;
            RwIm2DVertex *corner = &s_vertices[i * 6];
            SetCorner(&corner[0], rect.left, rect.bottom, shade, alpha);
            SetCorner(&corner[1], rect.right, rect.bottom, shade, alpha);
            SetCorner(&corner[2], rect.right, rect.top, shade, alpha);
            SetCorner(&corner[3], rect.left, rect.bottom, shade, alpha);
            SetCorner(&corner[4], rect.right, rect.top, shade, alpha);
            SetCorner(&corner[5], rect.left, rect.top, shade, alpha);
        }
        RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPETRILIST, s_vertices, batch * 6);
    }
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(vertexAlpha ? TRUE : FALSE));
    return true;
}
