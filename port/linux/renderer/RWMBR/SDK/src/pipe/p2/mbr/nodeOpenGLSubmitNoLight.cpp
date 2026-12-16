#include "nodeOpenGLSubmitNoLight.h"
#include "../baim3d.h"
#include "../bapipe.h"
#include "../../../plcore/baerr.h"
#include "../../../plcore/rwdbgerr.h"
#include "../../../../driver/mbr/barstate.h"
#include "../../../../gl2toes2/emuinternal.h"

#include <string.h>

typedef void (*rwOpenGLColorXFn)(const GLubyte *);

static rwIm3DPool *openGLImmPool;

// PC: the vertices are PC's RwIm3DVertex (RxObjSpace3DVertex: objVertex, objNormal, a D3DCOLOR, u, v), whose colour
// is B, G, R, A in memory where RWMBR's RwRGBA is R, G, B, A: it goes to the emulator with red and blue swapped
static void openGLColorFromD3D(const GLubyte *color)
{
    const GLubyte swapped[4] = {color[2], color[1], color[0], color[3]};

    emu_glColor4ubv(swapped);
}

static GLenum openGLPrimConvTbl[7];

static RwBool openGLImmInstanceNode(RxPipelineNodeInstance *self, const RxPipelineNodeParam *params);
static RwBool openGLSubmitNoLightNodeInit(RxNodeDefinition *self);
static RwBool openGLSubmitNoLightNode(RxPipelineNodeInstance *self, const RxPipelineNodeParam *params);

RxNodeDefinition *RxNodeDefinitionGetOpenGLImmInstance()
{
    static RwChar openglImmInstance_csl[] = "OpenGLImmInstance.csl";

    static RxNodeDefinition nodeOpenGLImmInstanceCSL = {
        openglImmInstance_csl,    {openGLImmInstanceNode, NULL, NULL, NULL, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL}, 0,
        rxNODEDEFCONST,           0,
    };

    return &nodeOpenGLImmInstanceCSL;
}

RxNodeDefinition *RxNodeDefinitionGetOpenGLSubmitNoLight()
{
    static RwChar openglSubmitNoLight_csl[] = "OpenGLSubmitNoLight.csl";

    static RxNodeDefinition nodeOpenGLSubmitNoLight = {
        openglSubmitNoLight_csl,  {openGLSubmitNoLightNode, openGLSubmitNoLightNodeInit, NULL, NULL, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL}, 0,
        rxNODEDEFCONST,           0,
    };

    return &nodeOpenGLSubmitNoLight;
}

static RwBool openGLImmInstanceNode(RxPipelineNodeInstance *self, const RxPipelineNodeParam *params)
{
    openGLImmPool = (rwIm3DPool *)RxPipelineNodeParamGetData(params);

    return TRUE;
}

static RwBool openGLSubmitNoLightNodeInit(RxNodeDefinition *self)
{
    memset(openGLPrimConvTbl, 0, sizeof(openGLPrimConvTbl));

    openGLPrimConvTbl[rwPRIMTYPELINELIST] = GL_LINES;
    openGLPrimConvTbl[rwPRIMTYPEPOLYLINE] = GL_LINE_STRIP;
    openGLPrimConvTbl[rwPRIMTYPETRILIST] = GL_TRIANGLES;
    openGLPrimConvTbl[rwPRIMTYPETRISTRIP] = GL_TRIANGLE_STRIP;
    openGLPrimConvTbl[rwPRIMTYPETRIFAN] = GL_TRIANGLE_FAN;

    return TRUE;
}

static RwBool openGLSubmitNoLightNode(RxPipelineNodeInstance *self, const RxPipelineNodeParam *params)
{
    const _rwIm3DPoolStash *stash;
    RwIm3DVertex *vertices;
    RwBool popModelMatrix;
    rwOpenGLColorXFn glColorXFn;

    popModelMatrix = FALSE;

    stash = &openGLImmPool->stash;

    vertices = (RwIm3DVertex *)openGLImmPool->elements;

    // PC: D3D9's Im3D submit (nodeD3D9SubmitNoLight.c's rxD3D9SubmitNode) turns vertex alpha blending on for every
    // draw whose transform wasn't flagged rwIM3D_ALLOPAQUE, off for one that was, and leaves it so, whatever
    // rwRENDERSTATEVERTEXALPHAENABLE the caller had set. Android's kept the caller's state, so CMirrors::RenderMirrorBuffer's
    // quad on SubUrban's mirror (vertex alpha off, SRCBLEND ZERO and DESTBLEND ONE, drawn only for the mirror's depth)
    // painted the mirror's buffer over the reflection, which PC's blend leaves untouched
    _rwOpenGLSetRenderState(rwRENDERSTATEVERTEXALPHAENABLE,
                            (stash->flags & rwIM3D_ALLOPAQUE) ? (void *)FALSE : (void *)TRUE);

    emu_glMatrixMode(GL_MODELVIEW);

    glColorXFn = openGLColorFromD3D; // PC: PC's colour order (was emu_glColor4ubv)

    if (stash->ltm != NULL)
    {
        popModelMatrix = !(stash->ltm->flags & rwMATRIXINTERNALIDENTITY);

        if (popModelMatrix)
        {
            emu_glPushAndLoadMatrix((float *)stash->ltm);
        }
    }

    if (stash->indices != NULL)
    {
        RwImVertexIndex *indices = stash->indices;

        emu_glBegin(openGLPrimConvTbl[stash->primType]);

        switch (stash->primType)
        {
        case rwPRIMTYPEPOLYLINE:
        case rwPRIMTYPETRISTRIP:
        case rwPRIMTYPETRIFAN:
        {
            RwUInt16 numVertices;

            numVertices = stash->numIndices;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numVertices--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[*indices++];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);
                }
            }
            else
            {
                while (numVertices--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[*indices++];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);
                }
            }
            break;
        }
        case rwPRIMTYPETRILIST:
        {
            RwUInt16 numTriangles;

            numTriangles = stash->numIndices / 3;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numTriangles--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[indices[0]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[1]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[2]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    indices += 3;
                }
            }
            else
            {
                while (numTriangles--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[indices[0]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[1]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[2]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    indices += 3;
                }
            }
            break;
        }
        case rwPRIMTYPELINELIST:
        {
            RwUInt16 numLines;

            numLines = stash->numIndices / 2;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numLines--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[indices[0]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[1]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glTexCoord2fv((const GLfloat *)&vert->u);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    indices += 2;
                }
            }
            else
            {
                while (numLines--)
                {
                    RwIm3DVertex *vert;

                    vert = &vertices[indices[0]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    vert = &vertices[indices[1]];

                    glColorXFn((const GLubyte *)&vert->color);
                    emu_glVertex3fv((const GLfloat *)&vert->objVertex);

                    indices += 2;
                }
            }
            break;
        }
        default:
        {
            RWERROR((E_RX_INVALIDPRIMTYPE));
            break;
        }
        }
    }
    else
    {
        emu_glBegin(openGLPrimConvTbl[stash->primType]);

        switch (stash->primType)
        {
        case rwPRIMTYPEPOLYLINE:
        case rwPRIMTYPETRISTRIP:
        case rwPRIMTYPETRIFAN:
        {
            RwUInt16 numVertices;

            numVertices = openGLImmPool->numElements;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numVertices--)
                {
                    glColorXFn((const GLubyte *)&vertices->color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices->u);
                    emu_glVertex3fv((const GLfloat *)&vertices->objVertex);
                    vertices++;
                }
            }
            else
            {
                while (numVertices--)
                {
                    glColorXFn((const GLubyte *)&vertices->color);
                    emu_glVertex3fv((const GLfloat *)&vertices->objVertex);
                    vertices++;
                }
            }
            break;
        }
        case rwPRIMTYPETRILIST:
        {
            RwUInt16 numTriangles;

            numTriangles = openGLImmPool->numElements / 3;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numTriangles--)
                {
                    glColorXFn((const GLubyte *)&vertices[0].color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices[0].u);
                    emu_glVertex3fv((const GLfloat *)&vertices[0].objVertex);

                    glColorXFn((const GLubyte *)&vertices[1].color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices[1].u);
                    emu_glVertex3fv((const GLfloat *)&vertices[1].objVertex);

                    glColorXFn((const GLubyte *)&vertices[2].color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices[2].u);
                    emu_glVertex3fv((const GLfloat *)&vertices[2].objVertex);
                    vertices += 3;
                }
            }
            else
            {
                while (numTriangles--)
                {
                    glColorXFn((const GLubyte *)&vertices[0].color);
                    emu_glVertex3fv((const GLfloat *)&vertices[0].objVertex);

                    glColorXFn((const GLubyte *)&vertices[1].color);
                    emu_glVertex3fv((const GLfloat *)&vertices[1].objVertex);

                    glColorXFn((const GLubyte *)&vertices[2].color);
                    emu_glVertex3fv((const GLfloat *)&vertices[2].objVertex);
                    vertices += 3;
                }
            }
            break;
        }
        case rwPRIMTYPELINELIST:
        {
            RwUInt16 numLines;

            numLines = openGLImmPool->numElements / 2;

            if (stash->flags & rwIM3D_VERTEXUV)
            {
                while (numLines--)
                {
                    glColorXFn((const GLubyte *)&vertices[0].color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices[0].u);
                    emu_glVertex3fv((const GLfloat *)&vertices[0].objVertex);

                    glColorXFn((const GLubyte *)&vertices[1].color);
                    emu_glTexCoord2fv((const GLfloat *)&vertices[1].u);
                    emu_glVertex3fv((const GLfloat *)&vertices[1].objVertex);
                    vertices += 2;
                }
            }
            else
            {
                while (numLines--)
                {
                    glColorXFn((const GLubyte *)&vertices[0].color);
                    emu_glVertex3fv((const GLfloat *)&vertices[0].objVertex);

                    glColorXFn((const GLubyte *)&vertices[1].color);
                    emu_glVertex3fv((const GLfloat *)&vertices[1].objVertex);
                    vertices += 2;
                }
            }
            break;
        }
        default:
        {
            RWERROR((E_RX_INVALIDPRIMTYPE));
            break;
        }
        }
    }

    emu_glEnd();

    if (popModelMatrix)
    {
        emu_glPopMatrix();
    }

    return TRUE;
}
