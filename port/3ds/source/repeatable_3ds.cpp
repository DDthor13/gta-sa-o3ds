#include "repeatable_3ds.h"

namespace {

bool repeatable;

}  // namespace

void PortRepeatableSet(bool enabled)
{
    repeatable = enabled;
}

bool PortRepeatable()
{
    return repeatable;
}

unsigned int PortRepeatableSeed(unsigned int salt)
{
    // Knuth multiplicative hash of the salt, fixed base
    return 0x5eed0716u ^ (salt * 2654435761u);
}
