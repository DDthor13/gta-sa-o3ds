#ifndef GTASA_3DS_SHOT_WRITER_H
#define GTASA_3DS_SHOT_WRITER_H

// Scripted pictures of both presented screens, written by a thread off core 0:
// - one picture pair is held at a time, and a second one waits for the writer
// - all calls belong to the main thread

// Copy both presented frames and queue them as NAME-LABEL-top.bmp and -bottom.bmp.
void PortShotTake(const char *name, const char *label);
// Log the last pair once its files are complete, never waiting.
void PortShotPoll();
// Wait for the pending pair, then end the writer and free its memory.
void PortShotShutdown();

#endif
