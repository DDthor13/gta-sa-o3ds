// Built with -fshort-enums, as libctru is
#include "ctru_abi_3ds.h"

// task-5.11: fails if the -fshort-enums property is lost
PORT_ABI_CHECK(lib_enum_view, __ARM_SIZEOF_MINIMAL_ENUM == 1);

DVLE_s *PortShaderEntry(DVLB_s *dvlb, unsigned index)
{
    if (!dvlb || index >= dvlb->numDVLE)
        return NULL;
    return &dvlb->DVLE[index];
}
