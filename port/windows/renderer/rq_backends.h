// written by tools/windowsrender.py: the render queue backends the Windows exes link (rq/RQBackend.cpp; on
// Linux port/linux/CMakeLists.txt writes its own)
#define GTASA_RQ_BACKENDS RQ_BACKEND("gles2", gles2_) RQ_BACKEND("vulkan", vk_)
