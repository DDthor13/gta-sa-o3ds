#ifndef GTASA_3DS_SKIN_JOBS_H
#define GTASA_3DS_SKIN_JOBS_H

// Asynchronous CPU skinning jobs scheduled on core 2:
// - queued once the frame's bones are final
// - each joined before its atomic's draw
// - inline without core 2, or by test switch
struct RpClump;

// Main thread, camera begun; false: all inline
bool PortSkinJobsBegin();
// Queues the clump's skinned atomics drawn
void PortSkinJobsAddClump(RpClump *clump);
// Ends queueing; counted as skinning time
void PortSkinJobsQueued();
// Before the frame's command list goes out
void PortSkinJobsEnd();
// Query or join already-drawn skinning jobs before partial submission.
bool PortSkinJobsDrawnDone();
void PortSkinJobsJoinDrawn();

// Run one prioritized far-replay job on the core 2 worker.
typedef void (*PortSkinFarJobEntry)(void *argument);
bool PortSkinJobsFarStart(PortSkinFarJobEntry entry, void *argument);
void PortSkinJobsFarJoin(unsigned long long *waited);

#endif
