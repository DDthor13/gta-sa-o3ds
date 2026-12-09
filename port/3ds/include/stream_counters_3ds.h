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

// Monotonic milliseconds, every build
unsigned int PortStreamMs();

#ifdef GTASA_3DS_COUNTERS
// Around one resource conversion; age since request
void PortStreamConvertBegin();
void PortStreamConvertEnd(int kind, unsigned int bytes, unsigned int ageMs);
// Around space making before a conversion
void PortStreamEvictBegin();
void PortStreamEvictEnd();
// Once per streaming update: queue length, oldest age
void PortStreamQueue(unsigned int requested, unsigned int oldestMs);
// One synchronous load of every request
void PortStreamSyncLoad(unsigned int ms, unsigned int requests, const void *caller);
#else
static inline void PortStreamConvertBegin() {}
static inline void PortStreamConvertEnd(int, unsigned int, unsigned int) {}
static inline void PortStreamEvictBegin() {}
static inline void PortStreamEvictEnd() {}
static inline void PortStreamQueue(unsigned int, unsigned int) {}
static inline void PortStreamSyncLoad(unsigned int, unsigned int, const void *) {}
#endif

#endif
