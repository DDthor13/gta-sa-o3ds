#ifndef GTASA_3DS_VERTEX_PATH_H
#define GTASA_3DS_VERTEX_PATH_H

// task-6.112: parts of the world vertex path a script changes
// - for the per-triangle session; values at start in brackets
// - the vpath step names them, in this order
// task-6.126: position, normal, texture coordinate, colours
enum PortVertexPath {
    // World attributes fetched in memory order, 1 to 5 [5]
    PORT_VPATH_ATTRIBUTES,
    // task-6.124: memory-order field mask, 0 follows attributes [0]
    PORT_VPATH_FIELDS,
    // Vertices copied at the fetched size, 0|1 [0]
    PORT_VPATH_PACK,
    // Vertices and indices copied to VRAM, 0|1 [0]
    PORT_VPATH_VRAM,
    // Index bits, 8 where a draw's indices fit, 8|16 [16]
    PORT_VPATH_INDEX,
    // Strips and fans copied as lists, 0|1 [0]
    PORT_VPATH_LIST,
    // Face culling: 0 as drawn, 1 back faces, 2 none [0]
    PORT_VPATH_CULL,
    // Every world vertex outside the view, 0|1 [0]
    PORT_VPATH_CLIP,
    // Percent of each draw's indices, 50|100|200 [100]
    PORT_VPATH_TRIS,
    // task-6.126: fixed normal where unused, 0|1 [1]
    PORT_VPATH_FOUR,
    PORT_VPATHS
};

// In source/render_3ds.cpp: from the next frame
// - false for a value outside the part's set
bool PortRenderSetVertexPath(int part, int value);

#endif
