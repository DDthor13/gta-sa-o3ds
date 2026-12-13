#ifndef GTASA_3DS_LINES_RATE_H
#define GTASA_3DS_LINES_RATE_H

// Controls whether corona and city-noise line checks run every second frame.
// - default: every frame, matching the original behavior
// - user/lines-half-rate: coronas and city noise alternate frames
// - a skipped frame keeps the last answer
void PortLinesHalfRateSet(bool on);
bool PortLinesHalfRate();

#endif
