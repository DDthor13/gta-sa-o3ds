#ifndef GTASA_3DS_REPEATABLE_H
#define GTASA_3DS_REPEATABLE_H

// task-8.16: repeatable test runs
// - the user/repeatable marker, read once at startup
// - game clock steps a fixed time a frame
// - random seeds do not follow the clock
// - streaming waits for reads, converts one unit a frame
// - scripted snaps wait for streaming, then freeze the game
// - entity seeds and phases do not follow the heap layout

// Game frames a second in a repeatable run
#define PORT_REPEATABLE_FPS 30

// Main thread, before the game starts
void PortRepeatableSet(bool enabled);
bool PortRepeatable();
// Fixed seed for one source; the salt tells sources apart
unsigned int PortRepeatableSeed(unsigned int salt);
// task-6.93: stand-in for an entity address in a seed or a phase
// - the address moves with the heap layout, the model and place do not
unsigned int PortRepeatableKey(float x, float y, float z, unsigned int model);
// task-6.93: stand-in for a game object's address, the order the objects were first seen
// - main thread only; past the table's size a key follows the address
unsigned int PortRepeatableAddressKey(const void *address);

#endif
