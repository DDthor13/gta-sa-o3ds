// PC: the names a render queue backend's set defines under the same names as every other backend's (RQBackend.h,
// #4685), made the set's own in the source. Not Android's: its RWMBR builds one backend.
//
// The build compiles each backend's units (rq/es2 and glue/rwmbr_gl.cpp; rq/vulkan) with RQ_BACKEND_PREFIX set to
// the set's prefix (gles2_, vk_) and this header included first (gcc's and clang's -include, MSVC's /FI): every name
// below is then <prefix><name> in the set's definitions and in its own calls, so the backends link into one
// executable side by side, each called through the table its RQBackendTable.cpp fills (<prefix>RQBackendFill), which
// RQBackend.cpp selects at start-up. Without RQ_BACKEND_PREFIX (the common code, the macOS port's single Metal set:
// RQ_SINGLE_BACKEND) every name stays as it is.
//
// These are the free functions both backends define (the table's entries, the commands, the glue); the static
// members among the table's entries (RQTexture::Create...) are declared and defined as RQ_BACKEND_MEMBER(name), which
// is the prefixed name in a set and the name elsewhere. A name a new backend defines that another already does, and
// that isn't here, stops the link (a duplicate definition): add it here.
#pragma once

#define RQ_BACKEND_CONCAT_(a, b) a##b
#define RQ_BACKEND_CONCAT(a, b) RQ_BACKEND_CONCAT_(a, b)

#if defined(RQ_BACKEND_PREFIX)
#define RQ_BACKEND_NAME(name) RQ_BACKEND_CONCAT(RQ_BACKEND_PREFIX, name)
#else
#define RQ_BACKEND_NAME(name) name
#endif
// a static member function a backend defines for its table (RQBackend.h's RQBACKEND_ENTRIES)
#define RQ_BACKEND_MEMBER(name) RQ_BACKEND_NAME(name)

#if defined(RQ_BACKEND_PREFIX)
// the table (RQBackendTable.cpp), which RQBackend.cpp asks for as <prefix>RQBackendFill
#define RQBackendFill RQ_BACKEND_NAME(RQBackendFill)

// the table's free functions (RQBackend.h's RQBACKEND_ENTRIES), and the glue's others (glue/renderer_glue.h)
#define RQCreateShader RQ_BACKEND_NAME(RQCreateShader)
#define RQDeleteShader RQ_BACKEND_NAME(RQDeleteShader)
#define PortRendererCreateContext RQ_BACKEND_NAME(PortRendererCreateContext)
#define PortRendererMakeCurrent RQ_BACKEND_NAME(PortRendererMakeCurrent)
#define PortRendererCanBlit RQ_BACKEND_NAME(PortRendererCanBlit)
#define PortRendererBindBackBuffer RQ_BACKEND_NAME(PortRendererBindBackBuffer)
#define PortRendererBlitFromBackBuffer RQ_BACKEND_NAME(PortRendererBlitFromBackBuffer)
#define OS_ScreenSwapBuffers RQ_BACKEND_NAME(OS_ScreenSwapBuffers)
#define RQGetVendor RQ_BACKEND_NAME(RQGetVendor)
#define RQGetRenderer RQ_BACKEND_NAME(RQGetRenderer)

// the commands (RQCommands.inl's, but rqFree and rqCopy: RenderQueue.cpp's)
#define RQ_Command_rqVertexBufferSelect RQ_BACKEND_NAME(RQ_Command_rqVertexBufferSelect)
#define RQ_Command_rqVertexBufferCreate RQ_BACKEND_NAME(RQ_Command_rqVertexBufferCreate)
#define RQ_Command_rqVertexBufferUpdate RQ_BACKEND_NAME(RQ_Command_rqVertexBufferUpdate)
#define RQ_Command_rqVertexBufferCPU RQ_BACKEND_NAME(RQ_Command_rqVertexBufferCPU)
#define RQ_Command_rqVertexBufferDelete RQ_BACKEND_NAME(RQ_Command_rqVertexBufferDelete)
#define RQ_Command_rqIndexBufferSelect RQ_BACKEND_NAME(RQ_Command_rqIndexBufferSelect)
#define RQ_Command_rqIndexBufferCreate RQ_BACKEND_NAME(RQ_Command_rqIndexBufferCreate)
#define RQ_Command_rqIndexBufferUpdate RQ_BACKEND_NAME(RQ_Command_rqIndexBufferUpdate)
#define RQ_Command_rqIndexBufferCPU RQ_BACKEND_NAME(RQ_Command_rqIndexBufferCPU)
#define RQ_Command_rqIndexBufferDelete RQ_BACKEND_NAME(RQ_Command_rqIndexBufferDelete)
#define RQ_Command_rqVertexStateCreate RQ_BACKEND_NAME(RQ_Command_rqVertexStateCreate)
#define RQ_Command_rqVertexStateApply RQ_BACKEND_NAME(RQ_Command_rqVertexStateApply)
#define RQ_Command_rqVertexStateDelete RQ_BACKEND_NAME(RQ_Command_rqVertexStateDelete)
#define RQ_Command_rqSetVertexDescription RQ_BACKEND_NAME(RQ_Command_rqSetVertexDescription)
#define RQ_Command_rqDrawIndexed RQ_BACKEND_NAME(RQ_Command_rqDrawIndexed)
#define RQ_Command_rqDrawNonIndexed RQ_BACKEND_NAME(RQ_Command_rqDrawNonIndexed)
#define RQ_Command_rqBuildShader RQ_BACKEND_NAME(RQ_Command_rqBuildShader)
#define RQ_Command_rqSelectShader RQ_BACKEND_NAME(RQ_Command_rqSelectShader)
#define RQ_Command_rqDeleteShader RQ_BACKEND_NAME(RQ_Command_rqDeleteShader)
#define RQ_Command_rqInitTexture RQ_BACKEND_NAME(RQ_Command_rqInitTexture)
#define RQ_Command_rqTextureMipMode RQ_BACKEND_NAME(RQ_Command_rqTextureMipMode)
#define RQ_Command_rqTextureWrap RQ_BACKEND_NAME(RQ_Command_rqTextureWrap)
#define RQ_Command_rqTextureMip RQ_BACKEND_NAME(RQ_Command_rqTextureMip)
#define RQ_Command_rqTextureAniso RQ_BACKEND_NAME(RQ_Command_rqTextureAniso)
#define RQ_Command_rqSelectTexture RQ_BACKEND_NAME(RQ_Command_rqSelectTexture)
#define RQ_Command_rqDeleteTexture RQ_BACKEND_NAME(RQ_Command_rqDeleteTexture)
#define RQ_Command_rqTargetCreate RQ_BACKEND_NAME(RQ_Command_rqTargetCreate)
#define RQ_Command_rqTargetSelect RQ_BACKEND_NAME(RQ_Command_rqTargetSelect)
#define RQ_Command_rqTargetDelete RQ_BACKEND_NAME(RQ_Command_rqTargetDelete)
#define RQ_Command_rqTargetViewport RQ_BACKEND_NAME(RQ_Command_rqTargetViewport)
#define RQ_Command_rqTargetClear RQ_BACKEND_NAME(RQ_Command_rqTargetClear)
#define RQ_Command_rqTargetScissor RQ_BACKEND_NAME(RQ_Command_rqTargetScissor)
#define RQ_Command_rqEnableDepthRead RQ_BACKEND_NAME(RQ_Command_rqEnableDepthRead)
#define RQ_Command_rqEnableDepthWrite RQ_BACKEND_NAME(RQ_Command_rqEnableDepthWrite)
#define RQ_Command_rqEnableBlend RQ_BACKEND_NAME(RQ_Command_rqEnableBlend)
#define RQ_Command_rqBlendFunc RQ_BACKEND_NAME(RQ_Command_rqBlendFunc)
#define RQ_Command_rqDepthFunc RQ_BACKEND_NAME(RQ_Command_rqDepthFunc)
#define RQ_Command_rqEnableStencil RQ_BACKEND_NAME(RQ_Command_rqEnableStencil)
#define RQ_Command_rqStencilFunc RQ_BACKEND_NAME(RQ_Command_rqStencilFunc)
#define RQ_Command_rqStencilOp RQ_BACKEND_NAME(RQ_Command_rqStencilOp)
#define RQ_Command_rqStencilWriteMask RQ_BACKEND_NAME(RQ_Command_rqStencilWriteMask)
#define RQ_Command_rqSetCull RQ_BACKEND_NAME(RQ_Command_rqSetCull)
#define RQ_Command_rqDisableCull RQ_BACKEND_NAME(RQ_Command_rqDisableCull)
#define RQ_Command_rqSetAlphaTest RQ_BACKEND_NAME(RQ_Command_rqSetAlphaTest)
#define RQ_Command_rqSetZBias RQ_BACKEND_NAME(RQ_Command_rqSetZBias)
#define RQ_Command_rqSetWindingOrder RQ_BACKEND_NAME(RQ_Command_rqSetWindingOrder)
#define RQ_Command_rqColorWriteMask RQ_BACKEND_NAME(RQ_Command_rqColorWriteMask)
#define RQ_Command_rqInit RQ_BACKEND_NAME(RQ_Command_rqInit)
#define RQ_Command_rqReadPixels RQ_BACKEND_NAME(RQ_Command_rqReadPixels)
#define RQ_Command_rqSwapBuffers RQ_BACKEND_NAME(RQ_Command_rqSwapBuffers)
#define RQ_Command_rqDebugMarker RQ_BACKEND_NAME(RQ_Command_rqDebugMarker)
#define RQ_Command_rqShutdown RQ_BACKEND_NAME(RQ_Command_rqShutdown)
#define RQ_Command_rqCleanup RQ_BACKEND_NAME(RQ_Command_rqCleanup)
#define RQ_Command_rqTextureFromBackBuffer RQ_BACKEND_NAME(RQ_Command_rqTextureFromBackBuffer)
#endif
