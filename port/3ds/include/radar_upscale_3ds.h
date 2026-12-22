#ifndef GTASA_3DS_RADAR_UPSCALE_H
#define GTASA_3DS_RADAR_UPSCALE_H

#include <stddef.h>
#include <stdint.h>

// Load map tiles from their source archive and upscale them 2x:
// - costs up to 2.5 MiB of texture memory during play
// - when false, tiles stay in the compressed texture cache
const bool PORT_RADAR_UPSCALE_DEFAULT = false;
// Native square dimension of world radar map tiles (radar00..radar143).
const uint32_t PORT_RADAR_TILE_DIM = 128u;
const uint32_t PORT_RADAR_TILE_TEXELS = PORT_RADAR_TILE_DIM * PORT_RADAR_TILE_DIM;
const uint32_t PORT_RADAR_UPSCALE_DIM = PORT_RADAR_TILE_DIM * 2u;
const uint32_t PORT_RADAR_UPSCALE_TEXELS = PORT_RADAR_UPSCALE_DIM * PORT_RADAR_UPSCALE_DIM;
// RGB565 storage of one decoded tile, and of one upscaled tile with its source as mip level 1.
const size_t PORT_RADAR_TILE_BYTES = PORT_RADAR_TILE_TEXELS * 2u;
const size_t PORT_RADAR_UPSCALE_BYTES = PORT_RADAR_UPSCALE_TEXELS * 2u + PORT_RADAR_TILE_BYTES;
const size_t PORT_RADAR_TILE_DXT1_BYTES = PORT_RADAR_TILE_TEXELS / 2u;
// Widest map range that magnifies tiles; its rotated window spans at most 4x4 tiles.
const float PORT_RADAR_UPSCALE_MAX_RANGE = 380.0f;
const uint32_t PORT_RADAR_UPSCALE_MAX_TILES = 16u;

// Rolling rows and lookup tables for one upscale pass, kept off the worker stack.
struct PortRadarUpscaleWork {
    uint32_t source[3][PORT_RADAR_TILE_DIM];
    uint32_t scaled[4][PORT_RADAR_UPSCALE_DIM];
    uint32_t reciprocal[257];
    uint8_t edgeWeight[224];
};

// Return true only for the 144 world radar tile names (radar00..radar143).
bool PortIsRadarTileName(const char *name);

// Return true when the map range magnifies tiles enough for upscaling to show.
bool PortRadarRangeWantsUpscale(float rangeMeters);

// Decide whether one more upscaled tile fits the tile cap, texture pool, and linear heap.
bool PortRadarCanUpscaleTile(uint32_t upscaledCount, size_t poolFreeBytes, size_t poolReserve,
                             size_t linearFreeBytes, size_t linearReserve);

// Decode one 128x128 opaque DXT1 level into bottom-up Morton-tiled RGB565 storage.
void PortRadarDecodeDxt1(const uint8_t *blocks, uint16_t *tiled);

// Upscale tiled 128x128 RGB565 texels 2x with edge-directed blending and halo-free sharpening.
void PortRadarUpscaleTile(const uint16_t *tiledSource, uint16_t *tiledOutput, PortRadarUpscaleWork *work);

#endif
