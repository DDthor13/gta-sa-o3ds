#ifndef GTASA_3DS_TOUCH_STICKS_H
#define GTASA_3DS_TOUCH_STICKS_H

// Touch geometry of the two virtual analog sticks on the lower screen half.
const int PORT_TOUCH_STICK_TOP = 120;
const int PORT_TOUCH_STICK_ZONE_WIDTH = 118;
const int PORT_TOUCH_STICK_CENTER_Y = 180;
const int PORT_TOUCH_STICK_LEFT_CENTER_X = 60;
const int PORT_TOUCH_STICK_RIGHT_CENTER_X = 260;
// Knob travel that reaches full deflection, and the drawn base and knob radii.
const int PORT_TOUCH_STICK_TRAVEL = 40;
const int PORT_TOUCH_STICK_BASE_RADIUS = 54;
const int PORT_TOUCH_STICK_KNOB_RADIUS = 20;
// Travel around the centre that still reads as rest.
const int PORT_TOUCH_STICK_DEAD_CENTER = 4;
// Raw deflection of a fully pushed Circle Pad or C-Stick.
const int PORT_TOUCH_STICK_RAW_MAX = 156;

enum PortTouchStick { PORT_TOUCH_STICK_NONE = 0, PORT_TOUCH_STICK_LEFT, PORT_TOUCH_STICK_RIGHT };

// Return the stick whose zone holds a touch point.
PortTouchStick PortTouchStickAt(int x, int y);
int PortTouchStickCenterX(PortTouchStick stick);
// Knob offset in screen pixels, limited to the travel circle.
void PortTouchStickKnob(PortTouchStick stick, int x, int y, int *outDx, int *outDy);
// Raw stick axes for a touch point, with up and right positive.
void PortTouchStickVector(PortTouchStick stick, int x, int y, int *outX, int *outY);
// Merge touch axes into physical raw axes; the larger deflection wins.
void PortTouchStickMerge(int touchX, int touchY, int *ioX, int *ioY);

#endif
