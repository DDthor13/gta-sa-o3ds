#ifndef GTASA_3DS_STREAM_COUNTERS_H
#define GTASA_3DS_STREAM_COUNTERS_H

// Resource kind identifiers reported to counters_3ds.cpp for streaming cost tracking.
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
// Returns the scheduled frame start in microseconds, or 0 before pacing starts.
unsigned int PortStreamSlotDeadlineUs();
// Last entry to the frame pacing
unsigned int PortStreamPaceUs();
// Test switch: CD order, unbounded conversion
void PortStreamSetLegacy(bool legacy);
bool PortStreamLegacy();
// Sets whether earlier completed streaming reads convert before later ones.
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
// Records this frame's streaming conversion budget in microseconds and floor status.
void PortStreamBudget(unsigned int budgetUs, bool floor);
// Records removal of a loaded streaming resource and its byte size.
void PortStreamRemoved(int index, unsigned int bytes);
// Reports a failed streaming conversion that was re-requested, with reason and details.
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
