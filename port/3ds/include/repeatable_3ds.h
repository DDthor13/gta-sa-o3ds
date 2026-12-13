#ifndef GTASA_3DS_REPEATABLE_H
#define GTASA_3DS_REPEATABLE_H

// Deterministic execution mode enabled by the user/repeatable marker file at startup:
// - advances the game clock by a fixed step per frame
// - derives random seeds, entity phases, and streaming pacing without clock or heap variance

// Game frames a second in a repeatable run
#define PORT_REPEATABLE_FPS 30

// Main thread, before the game starts
void PortRepeatableSet(bool enabled);
bool PortRepeatable();
// Fixed seed for one source; the salt tells sources apart
unsigned int PortRepeatableSeed(unsigned int salt);
// Deterministic substitute for an entity address using position and model instead of heap address.
unsigned int PortRepeatableKey(float x, float y, float z, unsigned int model);
// Deterministic key assigned by first-seen order on the main thread until table capacity fills.
unsigned int PortRepeatableAddressKey(const void *address);

#endif
