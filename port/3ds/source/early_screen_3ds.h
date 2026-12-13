#ifndef GTASA_3DS_EARLY_SCREEN_H
#define GTASA_3DS_EARLY_SCREEN_H

#include <stdint.h>

// task-56: pre-RenderWare top-screen error card (400x240 BGR8)
// - used only when RenderWare or game fonts cannot boot
void PortEarlyErrorScreen(const char *title, const char *const *lines, int lineCount,
                          const char *prompt, uint64_t timeoutMs);

#endif
