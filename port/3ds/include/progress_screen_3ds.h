#ifndef GTASA_3DS_PROGRESS_SCREEN_H
#define GTASA_3DS_PROGRESS_SCREEN_H

#include <stdint.h>

// Top-screen progress bar and modal notice UI state structures.
struct PortProgressRow {
    const char *label;
    const char *value;
};

struct PortProgressState {
    const char *title;
    const char *subtitle;
    // [0..1] for progress bar, < 0 for indeterminate pulse
    float fraction;
    const PortProgressRow *rows;
    int rowCount;
    const char *footer;
    const char *prompt;
};

void PortProgressScreenBegin(bool tryLoadSingleSplash);
void PortProgressScreenEnd();
bool PortProgressScreenActive();

void PortProgressScreenRender(const PortProgressState &state);

// Waits for any button press or timeoutMs (0 = no timeout)
// - returns false when Home / exit is requested
bool PortProgressScreenShowNotice(const char *title, const char *const *lines, int lineCount,
                                  const char *prompt, uint64_t timeoutMs);

// Game-loading and collision-cache progress helpers
void PortLoadProgressBegin();
void PortLoadProgressEnd();
void PortLoadProgressLoadingScreen(const char *msg, const char *msg2, bool buildingColCache);
void PortLoadProgressStep(const char *stage, int done, int total, bool buildingColCache);
void PortLoadProgressFlush(const char *stage, bool buildingColCache);

#endif
