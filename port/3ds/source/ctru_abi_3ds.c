// Built with -fshort-enums, as libctru is
#include "ctru_abi_3ds.h"

DVLE_s *PortShaderEntry(DVLB_s *dvlb, unsigned index)
{
    if (!dvlb || index >= dvlb->numDVLE)
        return NULL;
    return &dvlb->DVLE[index];
}
