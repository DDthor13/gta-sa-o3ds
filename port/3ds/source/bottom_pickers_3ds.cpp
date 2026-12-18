#include "bottom_pickers_3ds.h"

#include <stddef.h>
#include <string.h>

namespace {

const int PICKER_HEADER_HEIGHT = 26;
const int PICKER_BODY_Y0 = 30;
const int PICKER_BODY_Y1 = 234;
const int PICKER_MARGIN_X = 6;
const int PICKER_TILE_GAP = 4;
const int PICKER_CLOSE_X0 = 256;
const int PICKER_CLOSE_Y0 = 3;
const int PICKER_CLOSE_X1 = 314;
const int PICKER_CLOSE_Y1 = 23;

const int RADIO_COLS = 3;
const int RADIO_ROWS = 4;
const int RADIO_TILE_W = 100;
const int RADIO_TILE_H = 46;
const int RADIO_USER_TILE_H = 37;
const int RADIO_USER_OFF_H = 36;

const PortBottomRadioStationInfo kRadioStations[PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER] = {
    {1, "PLAYBACK FM", "PLAYBACK FM", "", 214, 72, 56},
    {2, "K-ROSE", "K-ROSE", "", 218, 152, 54},
    {3, "K-DST", "K-DST", "", 224, 118, 42},
    {4, "BOUNCE FM", "BOUNCE FM", "", 208, 72, 168},
    {5, "SF-UR", "SF-UR", "", 58, 186, 224},
    {6, "RADIO LOS SANTOS", "RADIO", "LOS SANTOS", 78, 182, 76},
    {7, "RADIO X", "RADIO X", "", 196, 54, 72},
    {8, "CSR 103.9", "CSR 103.9", "", 142, 94, 214},
    {9, "K-JAH WEST", "K-JAH WEST", "", 176, 196, 52},
    {10, "MASTER SOUNDS 98.3", "MASTER", "SOUNDS", 54, 174, 148},
    {11, "WCTR TALK", "WCTR", "", 118, 158, 216},
    {12, "USER TRACK PLAYER", "USER", "TRACKS", 232, 194, 72},
    {13, "RADIO OFF", "RADIO OFF", "", 110, 108, 102}
};

PortBottomRect MakePickerRect(int x0, int y0, int x1, int y1)
{
    PortBottomRect r;
    r.x0 = x0;
    r.y0 = y0;
    r.x1 = x1;
    r.y1 = y1;
    return r;
}

bool PickerRectContains(const PortBottomRect &r, int x, int y)
{
    return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

void InitPickerFrame(PortBottomOverlayMode mode, PortBottomPickerLayout *out)
{
    memset(out, 0, sizeof(*out));
    out->mode = mode;
    out->headerRect = MakePickerRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PICKER_HEADER_HEIGHT);
    out->closeRect = MakePickerRect(PICKER_CLOSE_X0, PICKER_CLOSE_Y0, PICKER_CLOSE_X1, PICKER_CLOSE_Y1);
    out->bodyRect = MakePickerRect(PICKER_MARGIN_X, PICKER_BODY_Y0, PORT_BOTTOM_SCREEN_WIDTH - PICKER_MARGIN_X,
                                   PICKER_BODY_Y1);
}

}  // namespace

void PortBottomBuildWeaponPickerLayout(uint16_t carriedSlotMask, int activeSlot, PortBottomPickerLayout *out)
{
    if (!out)
        return;

    InitPickerFrame(PORT_BOTTOM_OVERLAY_WEAPONS, out);

    // Always include the unarmed slot so the player can put weapons away.
    const uint16_t mask = (uint16_t)((carriedSlotMask | 1u) & 0x1FFFu);
    int slots[PORT_BOTTOM_WEAPON_SLOT_COUNT];
    int count = 0;
    for (int s = 0; s < PORT_BOTTOM_WEAPON_SLOT_COUNT; s++) {
        if ((mask & (uint16_t)(1u << s)) != 0)
            slots[count++] = s;
    }

    int cols = 2;
    int rows = 2;
    if (count <= 4) {
        cols = 2;
        rows = 2;
    } else if (count <= 8) {
        cols = 3;
        rows = 3;
    } else if (count <= 12) {
        cols = 4;
        rows = 3;
    } else {
        cols = 4;
        rows = 4;
    }

    const int bodyW = out->bodyRect.x1 - out->bodyRect.x0;
    const int bodyH = out->bodyRect.y1 - out->bodyRect.y0;
    const int tileW = (bodyW - PICKER_TILE_GAP * (cols - 1)) / cols;
    const int tileH = (bodyH - PICKER_TILE_GAP * (rows - 1)) / rows;
    const int totalW = cols * tileW + (cols - 1) * PICKER_TILE_GAP;
    const int totalH = rows * tileH + (rows - 1) * PICKER_TILE_GAP;
    const int startX = (PORT_BOTTOM_SCREEN_WIDTH - totalW) / 2;
    const int startY = out->bodyRect.y0 + (bodyH - totalH) / 2;

    out->cols = cols;
    out->rows = rows;
    out->tileCount = count;
    for (int i = 0; i < count; i++) {
        const int r = i / cols;
        const int c = i % cols;
        const int x0 = startX + c * (tileW + PICKER_TILE_GAP);
        const int y0 = startY + r * (tileH + PICKER_TILE_GAP);
        PortBottomPickerTile &tile = out->tiles[i];
        tile.rect = MakePickerRect(x0, y0, x0 + tileW, y0 + tileH);
        tile.value = slots[i];
        tile.active = (slots[i] == activeSlot);
        tile.row = r;
        tile.col = c;
    }
}

void PortBottomBuildRadioPickerLayout(int currentStation, bool hasUserTracks, PortBottomPickerLayout *out)
{
    if (!out)
        return;

    InitPickerFrame(PORT_BOTTOM_OVERLAY_RADIO, out);

    const int bodyH = out->bodyRect.y1 - out->bodyRect.y0;
    const int totalW = RADIO_COLS * RADIO_TILE_W + (RADIO_COLS - 1) * PICKER_TILE_GAP;
    const int startX = (PORT_BOTTOM_SCREEN_WIDTH - totalW) / 2;

    if (!hasUserTracks) {
        const int totalH = RADIO_ROWS * RADIO_TILE_H + (RADIO_ROWS - 1) * PICKER_TILE_GAP;
        const int startY = out->bodyRect.y0 + (bodyH - totalH) / 2;

        out->cols = RADIO_COLS;
        out->rows = RADIO_ROWS;
        out->tileCount = PORT_BOTTOM_RADIO_TILE_COUNT;
        int outIdx = 0;
        for (int i = 0; i < PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER; i++) {
            if (kRadioStations[i].stationId == PORT_RADIO_STATION_MP3)
                continue;
            const int r = outIdx / RADIO_COLS;
            const int c = outIdx % RADIO_COLS;
            const int x0 = startX + c * (RADIO_TILE_W + PICKER_TILE_GAP);
            const int y0 = startY + r * (RADIO_TILE_H + PICKER_TILE_GAP);
            PortBottomPickerTile &tile = out->tiles[outIdx++];
            tile.rect = MakePickerRect(x0, y0, x0 + RADIO_TILE_W, y0 + RADIO_TILE_H);
            tile.value = kRadioStations[i].stationId;
            tile.active = (tile.value == currentStation);
            tile.row = r;
            tile.col = c;
        }
        return;
    }

    // Place 12 stations in four rows and span Radio Off across the fifth row.
    const int stationRowsH = RADIO_ROWS * RADIO_USER_TILE_H + (RADIO_ROWS - 1) * PICKER_TILE_GAP;
    const int totalH = stationRowsH + PICKER_TILE_GAP + RADIO_USER_OFF_H;
    const int startY = out->bodyRect.y0 + (bodyH - totalH) / 2;

    out->cols = RADIO_COLS;
    out->rows = RADIO_ROWS + 1;
    out->tileCount = PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER;
    for (int i = 0; i < PORT_BOTTOM_RADIO_TILE_COUNT; i++) {
        const int r = i / RADIO_COLS;
        const int c = i % RADIO_COLS;
        const int x0 = startX + c * (RADIO_TILE_W + PICKER_TILE_GAP);
        const int y0 = startY + r * (RADIO_USER_TILE_H + PICKER_TILE_GAP);
        PortBottomPickerTile &tile = out->tiles[i];
        tile.rect = MakePickerRect(x0, y0, x0 + RADIO_TILE_W, y0 + RADIO_USER_TILE_H);
        tile.value = kRadioStations[i].stationId;
        tile.active = (tile.value == currentStation);
        tile.row = r;
        tile.col = c;
    }
    const int offY0 = startY + stationRowsH + PICKER_TILE_GAP;
    PortBottomPickerTile &offTile = out->tiles[PORT_BOTTOM_RADIO_TILE_COUNT];
    offTile.rect = MakePickerRect(startX, offY0, startX + totalW, offY0 + RADIO_USER_OFF_H);
    offTile.value = PORT_RADIO_STATION_OFF;
    offTile.active = (currentStation == PORT_RADIO_STATION_OFF);
    offTile.row = RADIO_ROWS;
    offTile.col = 0;
}

PortBottomPickerHitKind PortBottomHitTestPicker(const PortBottomPickerLayout &layout, int x, int y, int *outValue)
{
    if (outValue)
        *outValue = -1;
    if (layout.mode == PORT_BOTTOM_OVERLAY_NONE)
        return PORT_BOTTOM_PICKER_HIT_NONE;

    if (PickerRectContains(layout.closeRect, x, y) || PickerRectContains(layout.headerRect, x, y))
        return PORT_BOTTOM_PICKER_HIT_CLOSE;

    for (int i = 0; i < layout.tileCount; i++) {
        if (PickerRectContains(layout.tiles[i].rect, x, y)) {
            if (outValue)
                *outValue = layout.tiles[i].value;
            return PORT_BOTTOM_PICKER_HIT_TILE;
        }
    }
    return PORT_BOTTOM_PICKER_HIT_NONE;
}

bool PortBottomIsValidRadioPickerStation(int stationId, bool hasUserTracks)
{
    if (stationId == PORT_RADIO_STATION_MP3)
        return hasUserTracks;
    return (stationId >= PORT_RADIO_STATION_FIRST && stationId <= PORT_RADIO_STATION_LAST_BROADCAST) ||
           stationId == PORT_RADIO_STATION_OFF;
}

const PortBottomRadioStationInfo *PortBottomGetRadioStationInfo(int stationId)
{
    for (int i = 0; i < PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER; i++) {
        if (kRadioStations[i].stationId == stationId)
            return &kRadioStations[i];
    }
    return NULL;
}

const char *PortBottomWeaponSlotShortLabel(int slot)
{
    static const char *const kSlotLabels[PORT_BOTTOM_WEAPON_SLOT_COUNT] = {
        "FISTS", "MELEE", "HANDGUN", "SHOTGUN", "SMG",  "RIFLE", "SNIPER",
        "HEAVY", "THROWN", "SPECIAL", "GIFT",   "CHUTE", "DETON"
    };
    if (slot < 0 || slot >= PORT_BOTTOM_WEAPON_SLOT_COUNT)
        return "WEAPON";
    return kSlotLabels[slot];
}

const char *PortBottomWeaponTypeShortName(int weaponType)
{
    switch (weaponType) {
    case 0:
        return "FISTS";
    case 1:
        return "KNUCKLES";
    case 2:
        return "GOLF CLUB";
    case 3:
        return "NITESTICK";
    case 4:
        return "KNIFE";
    case 5:
        return "BAT";
    case 6:
        return "SHOVEL";
    case 7:
        return "POOL CUE";
    case 8:
        return "KATANA";
    case 9:
        return "CHAINSAW";
    case 10:
    case 11:
        return "DILDO";
    case 12:
    case 13:
        return "VIBRATOR";
    case 14:
        return "FLOWERS";
    case 15:
        return "CANE";
    case 16:
        return "GRENADE";
    case 17:
        return "TEAR GAS";
    case 18:
        return "MOLOTOV";
    case 19:
        return "ROCKET";
    case 20:
        return "HS ROCKET";
    case 21:
        return "BOMB";
    case 22:
        return "9MM";
    case 23:
        return "SILENCED";
    case 24:
        return "DEAGLE";
    case 25:
        return "SHOTGUN";
    case 26:
        return "SAWN-OFF";
    case 27:
        return "SPAS-12";
    case 28:
        return "MICRO SMG";
    case 29:
        return "MP5";
    case 30:
        return "AK-47";
    case 31:
        return "M4";
    case 32:
        return "TEC-9";
    case 33:
        return "RIFLE";
    case 34:
        return "SNIPER";
    case 35:
        return "RPG";
    case 36:
        return "HS ROCKET";
    case 37:
        return "FLAMER";
    case 38:
        return "MINIGUN";
    case 39:
        return "SATCHEL";
    case 40:
        return "DETONATOR";
    case 41:
        return "SPRAY CAN";
    case 42:
        return "EXTING.";
    case 43:
        return "CAMERA";
    case 44:
        return "NV GOGGLES";
    case 45:
        return "THERMAL";
    case 46:
        return "PARACHUTE";
    default:
        return "WEAPON";
    }
}
