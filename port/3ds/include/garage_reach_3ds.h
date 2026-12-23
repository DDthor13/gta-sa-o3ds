#ifndef GTASA_3DS_GARAGE_REACH_H
#define GTASA_3DS_GARAGE_REACH_H

#include <math.h>
#include <stddef.h>

// The matrix rows that give a point's world X and Y
const int PORT_GARAGE_REACH_ROWS = 8;
// Allowances in metres and as a factor, far above any rounding of the garage tests.
const float PORT_GARAGE_REACH_SLACK = 0.25f;
const float PORT_GARAGE_REACH_SCALE = 1.01f;
// Places and reaches in metres past which every garage gets the full test.
const float PORT_GARAGE_REACH_MAX_PLACE = 65536.0f;
const float PORT_GARAGE_REACH_MAX = 1000.0f;

// Horizontal circle round an entity's position that holds all its collision spheres.
struct PortGarageReach {
    // What the circle was measured from
    const void *entity;
    const void *collision;
    float rows[PORT_GARAGE_REACH_ROWS];
    float reach;
    // False when a value is out of range or not a number
    bool usable;
};

inline void PortGarageReachForget(PortGarageReach *reach)
{
    reach->entity = NULL;
}

inline bool PortGarageReachCurrent(const PortGarageReach &reach, const void *entity, const void *collision,
                                   const float *rows)
{
    if (reach.entity != entity || reach.collision != collision)
        return false;
    for (int i = 0; i < PORT_GARAGE_REACH_ROWS; i++)
        if (!(reach.rows[i] == rows[i]))
            return false;
    return true;
}

inline void PortGarageReachStart(PortGarageReach *reach, const void *entity, const void *collision, const float *rows)
{
    reach->entity = entity;
    reach->collision = collision;
    for (int i = 0; i < PORT_GARAGE_REACH_ROWS; i++)
        reach->rows[i] = rows[i];
    reach->reach = 0.0f;
    reach->usable = fabsf(rows[3]) <= PORT_GARAGE_REACH_MAX_PLACE && fabsf(rows[7]) <= PORT_GARAGE_REACH_MAX_PLACE;
}

// Widens the circle by one sphere, given its world centre.
inline void PortGarageReachAdd(PortGarageReach *reach, float x, float y, float radius)
{
    const float dx = x - reach->rows[3];
    const float dy = y - reach->rows[7];
    const float far = sqrtf(dx * dx + dy * dy) + radius;
    if (!(radius >= 0.0f && far <= PORT_GARAGE_REACH_MAX))
        reach->usable = false;
    else if (far > reach->reach)
        reach->reach = far;
}

// Returns true only when every sphere fails the garage's own test along one of its sides:
// - the sides are unit vectors, so no sphere lies further along one than the reach
// - they need not be at right angles, and height is left out
// - a value that is not a number fails each comparison and gives false
inline bool PortGarageBeyondReach(const PortGarageReach &reach, float baseX, float baseY, float side1X, float side1Y,
                                  float length1, float side2X, float side2Y, float length2, float margin)
{
    if (!reach.usable)
        return false;
    const float limit = reach.reach * PORT_GARAGE_REACH_SCALE + PORT_GARAGE_REACH_SLACK + margin;
    const float dx = reach.rows[3] - baseX;
    const float dy = reach.rows[7] - baseY;
    const float along1 = dx * side1X + dy * side1Y;
    if (along1 < -limit || along1 > length1 + limit)
        return true;
    const float along2 = dx * side2X + dy * side2Y;
    return along2 < -limit || along2 > length2 + limit;
}

#ifdef GTASA_3DS_GARAGE_CHECK
// Metres of clearance below which a comparison counts as near.
const float PORT_GARAGE_CHECK_NEAR = 3.0f;

// Returns how far a sphere stays clear of one pair of sides, negative when it reaches between them.
inline float PortGarageCheckGap(float along, float length, float reach)
{
    return (along < length - along ? -along : along - length) - reach;
}

// Check builds run the full test every time and count the early answers it contradicts:
// - clearance is the metres from the nearest sphere to the garage seen from above
void PortGarageCheckCount(bool beyond, bool outside, float clearance);
void PortGarageCheckState(const char *name, int index, int from, int to);
// Logs the counts since the start of the run.
void PortGarageCheckWrite(const char *label);
#endif

#endif
