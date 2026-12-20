#pragma once
#include <stdbool.h>
#include <stdint.h>

// Fire task state with the original 16.16 coordinates and 32-bit wrap rules.
typedef struct {
    uint32_t x, y, vx, vy, collided;
} FireMotion;

typedef struct {
    uint32_t tick, rng, activity_a, activity_b, wind, gravity;
    int32_t rules;
} FireWorld;

typedef struct {
    const uint8_t *indices;
    uint32_t pitch;
    int32_t left, top, right, bottom;
} FireMask;

// The final guest-visible state of the logical movement frame.
typedef struct {
    uint32_t last_clear_x, last_clear_y, step;
    int32_t point_x, point_y;
    uint32_t point_return, backedges, groups, skipped;
    bool stepped, computed_step, moved, outside, poll_due;
} FireMotionBoundary;

bool fire_motion_boundary(FireMotion *particle, FireWorld *world,
                          const FireMask *mask, FireMotionBoundary *boundary);
