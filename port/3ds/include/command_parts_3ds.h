#ifndef GTASA_3DS_COMMAND_PARTS_H
#define GTASA_3DS_COMMAND_PARTS_H

// Flushes pending GPU command-list parts when enough draws have accumulated.
// - called between entities in render_3ds.cpp entity loops
void PortRenderPartPoint();

// Marks the far-pass boundaries to record and verify its command state.
void PortRenderFarBegin();
void PortRenderFarEnd();

// Pass boundaries where accumulated GPU commands can flush early.
// - after the alpha lists, after grass, before 2D
enum PortPartTail
{
    PORT_PART_AFTER_ALPHA,
    PORT_PART_AFTER_GRASS,
    PORT_PART_BEFORE_2D,
};

// Sends the list so far at a pass boundary
void PortRenderPartTail(int point);

// Finishes left-eye 3D submission and replays right-eye 3D before 2D post-effects
void PortRenderEnd3D();

// Configures optical-infinity stereo projection depth for upcoming skybox geometry draws
void PortRenderSetInfinityDepth(bool enabled);

// Sets active stereo convergence context from interior state and camera aiming mode
void PortRenderSetStereoContext(bool inInterior, bool closeAim);

// Returns true when stereoscopic dual-eye rendering is enabled for this session
bool PortRenderStereoActive();

// Prepares sequential per-eye front-buffer post-effect rendering onto eye 0 or 1
bool PortRenderPostBeginEye(int eye);

// Restores mono 2D render target state after per-eye post-effect passes complete
void PortRenderPostEnd();

// Begins the shared stereo sky and ultra-far horizon pass on the left eye
bool PortRenderStereoBeginSharedHorizon();

// Copies the shared stereo horizon color and depth buffers into the right eye
void PortRenderStereoCommitSharedHorizon();

// Controls O(N) front-to-back opaque entity sorting before world draw submission
void PortRenderSetOpaqueSort(bool enabled);
bool PortRenderOpaqueSort();

// Controls strictly gated PICA200 early depth rejection on opaque world draws
void PortRenderSetEarlyDepth(bool enabled);

#endif
