#ifndef GTASA_3DS_LINES_RATE_H
#define GTASA_3DS_LINES_RATE_H

// task-6.88: two callers' lines every second frame
// - default: every frame, as on PC
// - user/lines-half-rate: coronas and city noise alternate
// - a skipped frame keeps the last answer
void PortLinesHalfRateSet(bool on);
bool PortLinesHalfRate();

#endif
