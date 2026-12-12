// PC: compiled into each render queue backend's set (RQBackend.h, #4685), with its prefix (RQBackendNames.h): the
// set's own functions into the table, which RQBackend.cpp asks for by the prefixed name (<prefix>RQBackendFill)
#include "RQBackend.h"

#ifndef RQ_BACKEND_DESCRIPTION
#define RQ_BACKEND_DESCRIPTION "?"
#endif
#ifndef RQ_BACKEND_VULKAN_WINDOW
#define RQ_BACKEND_VULKAN_WINDOW 0
#endif
#ifndef RQ_BACKEND_METAL_WINDOW
#define RQ_BACKEND_METAL_WINDOW 0
#endif

#define RQCOMMAND(name, size) void RQ_Command_##name(char *&qData);
#include "RQCommands.inl"
#undef RQCOMMAND

extern "C" void RQBackendFill(RQBackend *table)
{
    table->description = RQ_BACKEND_DESCRIPTION;
    table->vulkanWindow = RQ_BACKEND_VULKAN_WINDOW != 0;
    table->metalWindow = RQ_BACKEND_METAL_WINDOW != 0;
#define RQCOMMAND(name, size) table->commands[name] = RQ_Command_##name;
#include "RQCommands.inl"
#undef RQCOMMAND
#define RQBACKEND_ENTRY(field, ret, function, params, args) table->field = &function;
    RQBACKEND_ENTRIES
#undef RQBACKEND_ENTRY
}
