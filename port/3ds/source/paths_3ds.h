#ifndef GTASA_3DS_PATHS_H
#define GTASA_3DS_PATHS_H

#include <stdio.h>

#include "paths_public_3ds.h"

FILE *PortOpenPath(const char *path, const char *mode);
void PortMakeUserDirectories();
// Name the first audio file whose absence or cut size stops the sound from starting.
bool PortFindBrokenAudioFile(char *name, size_t nameSize);

// Test harness and benchmark boot switches under user/; always false or -1 when disabled.
bool PortTestNewGameRequested();
int PortReadTestInputScript(char *text, unsigned size);
int PortReadTestUpdateMock(char *text, unsigned size);
bool PortTestFlushExplicitRequested();
bool PortTestFlushBlanketRequested();
bool PortTestDrawCitro3dRequested();
bool PortTestDrawCompareRequested();
bool PortTestIm2DImmediateRequested();
bool PortTestIm2DCompareRequested();
bool PortTestCommandWholeRequested();
bool PortTestPartsCompareRequested();
bool PortTestStreamLegacyRequested();
bool PortTestTexCacheRequested();
bool PortTestTexCacheCore1Requested();
bool PortTestDrawCostWholeRequested();
bool PortTestTexCacheOffRequested();
bool PortTestCore0Requested();
bool PortTestSkinInlineRequested();
bool PortTestSkinVerifyRequested();
bool PortTestSkinJoinDrawRequested();
bool PortTestGrassPerPlantRequested();
bool PortTestGrassRunsRequested();
bool PortTestEtc1BenchRequested();
bool PortTestVehicleFarWheelsRequested();
bool PortTestVehicleWheelsApartRequested();
bool PortTestGrassKeptRequested();
bool PortTestLinesHalfRateRequested();
bool PortTestRepeatableRequested();
bool PortPcLogosRequested();
int PortReadDrawDistanceFile(char *text, unsigned size);
int PortReadVehicleLodFile(char *text, unsigned size);
int PortReadMemoryCapsFile(char *text, unsigned size);

#endif
