#ifndef GTASA_3DS_UPDATER_H
#define GTASA_3DS_UPDATER_H

#include <stdint.h>

// State machine and background worker interface for checking and installing releases.
enum PortUpdateState {
    PORT_UPDATE_IDLE,
    PORT_UPDATE_CHECKING,
    PORT_UPDATE_UP_TO_DATE,
    PORT_UPDATE_AVAILABLE,
    PORT_UPDATE_DOWNLOADING,
    PORT_UPDATE_VERIFYING,
    PORT_UPDATE_INSTALLING,
    PORT_UPDATE_READY_RESTART,
    PORT_UPDATE_STAGED_CIA,
    PORT_UPDATE_ERROR
};

struct PortUpdateStatus {
    PortUpdateState state;
    bool isCia;
    bool customBranding;
    char currentVersion[32];
    char latestVersion[32];
    char releaseTag[48];
    char assetName[96];
    char detail[128];
    char releaseNotes[512];
    uint32_t bytesDone;
    uint32_t bytesTotal;
};

#ifdef __cplusplus
extern "C" {
#endif

void PortUpdateInit(int argc, char **argv, bool installedCia);
void PortUpdateStartBackgroundCheck();
void PortUpdateCheckNow();
void PortUpdateStartInstall();
void PortUpdateCancel();
void PortUpdatePoll();
void PortUpdateShutdown();
void PortUpdateGetStatus(PortUpdateStatus *out);
bool PortUpdateHasAvailable();
// Return the running build's version string, as compared against releases.
const char *PortUpdateCurrentVersion();
bool PortUpdateConsumeAutoOpen();
bool PortUpdateAutoRestartReady();
void PortUpdateRequestRestart();
bool PortUpdateRestartPending();
bool PortUpdateSkipInitialBanner();
void PortUpdateFinishRestart(uint64_t titleId);

#ifdef __cplusplus
}
#endif

#endif
