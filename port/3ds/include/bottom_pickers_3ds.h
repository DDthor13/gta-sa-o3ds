#ifndef GTASA_3DS_BOTTOM_PICKERS_H
#define GTASA_3DS_BOTTOM_PICKERS_H

#include <stdint.h>

const int PORT_BOTTOM_SCREEN_WIDTH = 320;
const int PORT_BOTTOM_SCREEN_HEIGHT = 240;

const int PORT_BOTTOM_PICKER_MAX_TILES = 16;
const int PORT_BOTTOM_WEAPON_SLOT_COUNT = 13;
const int PORT_BOTTOM_RADIO_TILE_COUNT = 12;
const int PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER = 13;

const int PORT_RADIO_STATION_FIRST = 1;
const int PORT_RADIO_STATION_LAST_BROADCAST = 11;
const int PORT_RADIO_STATION_MP3 = 12;
const int PORT_RADIO_STATION_OFF = 13;

// Pixel-exact standard font scales matched to bitmap tiers zero and one.
const float PORT_PICKER_FONT_HEADER_SX = 0.30f;
const float PORT_PICKER_FONT_HEADER_SY = 0.60f;
const float PORT_PICKER_FONT_SUBHEADER_SX = 0.28f;
const float PORT_PICKER_FONT_SUBHEADER_SY = 0.56f;
const float PORT_PICKER_FONT_PILL_SX = 0.28f;
const float PORT_PICKER_FONT_PILL_SY = 0.56f;
const float PORT_PICKER_FONT_TILE_SX = 0.28f;
const float PORT_PICKER_FONT_TILE_SY = 0.56f;
const float PORT_PICKER_FONT_CLOSE_SX = 0.25f;
const float PORT_PICKER_FONT_CLOSE_SY = 0.50f;
const float PORT_PICKER_FONT_TILE_COMPACT_SX = 0.24f;
const float PORT_PICKER_FONT_TILE_COMPACT_SY = 0.48f;

enum PortBottomOverlayMode {
    PORT_BOTTOM_OVERLAY_NONE = 0,
    PORT_BOTTOM_OVERLAY_WEAPONS = 1,
    PORT_BOTTOM_OVERLAY_RADIO = 2
};

enum PortBottomPickerHitKind {
    PORT_BOTTOM_PICKER_HIT_NONE = 0,
    PORT_BOTTOM_PICKER_HIT_TILE = 1,
    PORT_BOTTOM_PICKER_HIT_CLOSE = 2
};

struct PortBottomRect {
    int x0;
    int y0;
    int x1;
    int y1;
};

struct PortBottomPickerTile {
    PortBottomRect rect;
    int value;
    bool active;
    int row;
    int col;
};

struct PortBottomPickerLayout {
    PortBottomOverlayMode mode;
    PortBottomRect headerRect;
    PortBottomRect closeRect;
    PortBottomRect bodyRect;
    int cols;
    int rows;
    int tileCount;
    PortBottomPickerTile tiles[PORT_BOTTOM_PICKER_MAX_TILES];
};

struct PortBottomRadioStationInfo {
    int stationId;
    const char *fullName;
    const char *line1;
    const char *line2;
    uint8_t accentR;
    uint8_t accentG;
    uint8_t accentB;
};

void PortBottomBuildWeaponPickerLayout(uint16_t carriedSlotMask, int activeSlot, PortBottomPickerLayout *out);
void PortBottomBuildRadioPickerLayout(int currentStation, bool hasUserTracks, PortBottomPickerLayout *out);
PortBottomPickerHitKind PortBottomHitTestPicker(const PortBottomPickerLayout &layout, int x, int y, int *outValue);

bool PortBottomIsValidRadioPickerStation(int stationId, bool hasUserTracks);
const PortBottomRadioStationInfo *PortBottomGetRadioStationInfo(int stationId);
const char *PortBottomWeaponSlotShortLabel(int slot);
const char *PortBottomWeaponTypeShortName(int weaponType);

#endif
