#ifndef GTASA_3DS_COMMAND_PARTS_H
#define GTASA_3DS_COMMAND_PARTS_H

// task-6.99: the command list in parts
// - in source/render_3ds.cpp
// - entity loops call it between entities
// - sends the list so far once enough draws wait
void PortRenderPartPoint();

// task-8.65: record and verify the far pass
void PortRenderFarBegin();
void PortRenderFarEnd();

// task-6.106: points between the passes after them
// - after the alpha lists, after grass, before 2D
enum PortPartTail
{
    PORT_PART_AFTER_ALPHA,
    PORT_PART_AFTER_GRASS,
    PORT_PART_BEFORE_2D,
};

// Sends the list so far at a pass boundary
void PortRenderPartTail(int point);

#endif
