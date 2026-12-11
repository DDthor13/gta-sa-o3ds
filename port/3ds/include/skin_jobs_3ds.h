#ifndef GTASA_3DS_SKIN_JOBS_H
#define GTASA_3DS_SKIN_JOBS_H

// task-6.43: skinning jobs on core 2 (decision-16)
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
// task-6.99: before a part of it goes out
bool PortSkinJobsDrawnDone();
void PortSkinJobsJoinDrawn();

// task-8.65: one prioritized far-replay job
typedef void (*PortSkinFarJobEntry)(void *argument);
bool PortSkinJobsFarStart(PortSkinFarJobEntry entry, void *argument);
void PortSkinJobsFarJoin(unsigned long long *waited);

#endif
