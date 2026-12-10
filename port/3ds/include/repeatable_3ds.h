#ifndef GTASA_3DS_REPEATABLE_H
#define GTASA_3DS_REPEATABLE_H

// task-8.16: repeatable test runs
// - the user/repeatable marker, read once at startup
// - game clock steps a fixed time a frame
// - random seeds do not follow the clock
// - streaming waits for reads, converts one unit a frame
// - scripted snaps wait for streaming, then freeze the game

// Game frames a second in a repeatable run
#define PORT_REPEATABLE_FPS 30

// Main thread, before the game starts
void PortRepeatableSet(bool enabled);
bool PortRepeatable();
// Fixed seed for one source; the salt tells sources apart
unsigned int PortRepeatableSeed(unsigned int salt);

#endif
