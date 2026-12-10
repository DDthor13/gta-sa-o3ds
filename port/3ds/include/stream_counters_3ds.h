#ifndef GTASA_3DS_STREAM_COUNTERS_H
#define GTASA_3DS_STREAM_COUNTERS_H

// task-6.34: streaming costs for the frame counters
// - game code reports, counters_3ds.cpp sums
// - kinds of one converted resource
#define PORT_STREAM_MAP 0
#define PORT_STREAM_CLUMP 1
#define PORT_STREAM_PED 2
#define PORT_STREAM_VEHICLE 3
#define PORT_STREAM_TXD 4
#define PORT_STREAM_COL 5
#define PORT_STREAM_OTHER 6
#define PORT_STREAM_KINDS 7

// Load-order hints, lower loads first
// - in view: distance in metres, below GAMEPLAY
// - gameplay: peds, vehicles, scripts, dependencies
// - ring: RING plus distance in metres
#define PORT_STREAM_HINT_GAMEPLAY 0x2000
#define PORT_STREAM_HINT_RING 0x4000
#define PORT_STREAM_HINT_METRES_MAX 0x1fff

// Monotonic milliseconds, every build
unsigned int PortStreamMs();
// Monotonic microseconds, every build; wraps
unsigned int PortStreamUs();
// task-6.50: scheduled start of the next frame
// - 0 before the pacing has a blank time
unsigned int PortStreamSlotDeadlineUs();
// Last entry to the frame pacing
unsigned int PortStreamPaceUs();
// Test switch: CD order, unbounded conversion
void PortStreamSetLegacy(bool legacy);
bool PortStreamLegacy();
// task-8.56: earlier read converts first, else alternate
void PortStreamSetReadOrder(bool readOrder);
bool PortStreamReadOrder();

#ifdef GTASA_3DS_COUNTERS
// Around one resource conversion
// - age since request, load-order hint
void PortStreamConvertBegin();
void PortStreamConvertEnd(int index, int kind, unsigned int bytes, unsigned int ageMs, int hint);
// Around space making before a conversion
void PortStreamEvictBegin();
void PortStreamEvictEnd();
// Once per streaming update: queue length, oldest age
void PortStreamQueue(unsigned int requested, unsigned int oldestMs);
// One synchronous load of every request
void PortStreamSyncLoad(unsigned int ms, unsigned int requests, const void *caller);
// One scene load, its caller
void PortStreamLoadScene(unsigned int ms, const void *caller);
// One in-view entity drawn without its model
void PortStreamMissingInView();
// One per-frame read pick: its hint, best waiting
void PortStreamPick(int hint, int bestHint);
// task-6.50: this frame's conversion budget, us
void PortStreamBudget(unsigned int budgetUs, bool floor);
// task-6.49: one loaded resource removed, its bytes
void PortStreamRemoved(int index, unsigned int bytes);
// task-6.17: one conversion failed and was requested again
// task-8.47: superseded, without the path
// void PortStreamConvertFailed(int index, int kind, int dictionary, bool dictionaryLoaded);
// task-8.47: also why, and more key=value pairs
void PortStreamConvertFailed(int index, int kind, int dictionary, bool dictionaryLoaded, const char *why,
                             const char *more);
#else
static inline void PortStreamConvertBegin() {}
static inline void PortStreamConvertEnd(int, int, unsigned int, unsigned int, int) {}
static inline void PortStreamEvictBegin() {}
static inline void PortStreamEvictEnd() {}
static inline void PortStreamQueue(unsigned int, unsigned int) {}
static inline void PortStreamSyncLoad(unsigned int, unsigned int, const void *) {}
static inline void PortStreamLoadScene(unsigned int, const void *) {}
static inline void PortStreamMissingInView() {}
static inline void PortStreamPick(int, int) {}
static inline void PortStreamBudget(unsigned int, bool) {}
static inline void PortStreamRemoved(int, unsigned int) {}
static inline void PortStreamConvertFailed(int, int, int, bool, const char *, const char *) {}
#endif

#endif
