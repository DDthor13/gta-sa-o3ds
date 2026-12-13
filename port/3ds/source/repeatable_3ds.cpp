#include "repeatable_3ds.h"

#include <stddef.h>

namespace {

bool repeatable;

// Open-addressed table mapping pointer addresses to deterministic first-seen indices.
const unsigned int ADDRESS_SLOTS = 4096;
const void *seenAddress[ADDRESS_SLOTS];
unsigned int seenNumber[ADDRESS_SLOTS];
unsigned int seenCount;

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

unsigned int PortRepeatableKey(float x, float y, float z, unsigned int model)
{
    // Place in 1/16 m steps, folded through the seed hash
    unsigned int key = PortRepeatableSeed(model);
    key = PortRepeatableSeed(key ^ (unsigned int)(int)(x * 16.0f));
    key = PortRepeatableSeed(key ^ (unsigned int)(int)(y * 16.0f));
    return PortRepeatableSeed(key ^ (unsigned int)(int)(z * 16.0f));
}

unsigned int PortRepeatableAddressKey(const void *address)
{
    // Open addressing on the address; the key hashes the first-seen number
    unsigned int slot = ((unsigned int)(size_t)address >> 3) * 2654435761u >> 20;
    for (unsigned int tries = 0; tries < ADDRESS_SLOTS; tries++, slot = (slot + 1) % ADDRESS_SLOTS) {
        if (seenAddress[slot] == address)
            return PortRepeatableSeed(seenNumber[slot] + 1);
        if (!seenAddress[slot]) {
            // Three quarters full: the rest follow the address
            if (seenCount >= ADDRESS_SLOTS / 4 * 3)
                break;
            seenAddress[slot] = address;
            seenNumber[slot] = seenCount++;
            return PortRepeatableSeed(seenNumber[slot] + 1);
        }
    }
    return PortRepeatableSeed((unsigned int)(size_t)address);
}
