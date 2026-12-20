#include "native_fire_motion.h"

static uint32_t fixed_product(uint32_t value, uint32_t factor)
{
    const int64_t product = (int64_t)(int32_t)value * (int32_t)factor;
    return (uint32_t)((uint64_t)product >> 16);
}

static uint32_t coordinate(uint32_t position, uint32_t increment, int32_t rules)
{
    const uint32_t sum = position + increment;
    if (rules < 392)
        return sum;
    if ((int32_t)position < 0 && (int32_t)increment < 0 && (int32_t)sum > 0)
        return 0x80000000u;
    if ((int32_t)position > 0 && (int32_t)increment > 0 && (int32_t)sum < 0)
        return 0x7fffffffu;
    return sum;
}

static int32_t pixel(uint32_t fixed)
{
    return (int16_t)(fixed >> 16);
}

static uint32_t absolute_bits(uint32_t value)
{
    const uint32_t sign = 0u - (value >> 31);
    return (value ^ sign) - sign;
}

static uint32_t random_force(FireWorld *world)
{
    world->rng = (world->tick + world->rng) * 1664525u + 1013904223u;
    return (world->rng & 0xffffu) - 0x8000u;
}

static inline bool read_point(const FireMask *mask, FireMotionBoundary *boundary,
                              uint32_t return_pc, int32_t x, int32_t y)
{
    boundary->point_x = x;
    boundary->point_y = y;
    boundary->point_return = return_pc;
    if (x < mask->left || x >= mask->right || y < mask->top || y >= mask->bottom) {
        boundary->outside = true;
        return false;
    }
    const uint32_t offset = (uint32_t)y * mask->pitch + ((uint32_t)x >> 3);
    return (mask->indices[offset] >> ((uint32_t)x & 7u)) & 1u;
}

static inline bool observe_backedge(FireMotionBoundary *boundary)
{
    if (++boundary->backedges >= 4096u) {
        boundary->poll_due = true;
        return false;
    }
    return true;
}

// A span is confined to one integer point in the same bitmap. The final
// fixed-point position and every logical backedge remain observable.
static inline bool same_clear_pixel(const FireMotion *particle, uint32_t fraction,
                                    uint32_t x, uint32_t y,
                                    uint32_t *fixed_x, uint32_t *fixed_y)
{
    const int64_t dx = ((int64_t)(int32_t)particle->vx * fraction) >> 16;
    const int64_t dy = ((int64_t)(int32_t)particle->vy * fraction) >> 16;
    const int64_t next_x = (int64_t)(int32_t)particle->x + dx;
    const int64_t next_y = (int64_t)(int32_t)particle->y + dy;
    if (next_x < INT32_MIN || next_x > INT32_MAX || next_y < INT32_MIN || next_y > INT32_MAX)
        return false;
    *fixed_x = (uint32_t)next_x;
    *fixed_y = (uint32_t)next_y;
    return (*fixed_x >> 16) == (x >> 16) && (*fixed_y >> 16) == (y >> 16);
}

static inline void extend_clear_span(const FireMotion *particle, uint32_t step, uint32_t limit,
                                     uint32_t *fraction, uint32_t *x, uint32_t *y,
                                     FireMotionBoundary *boundary)
{
    if (boundary->outside || !step || *fraction >= limit || boundary->backedges >= 4095u)
        return;
    uint32_t cap = (limit - *fraction) / step;
    const uint32_t budget = 4095u - boundary->backedges;
    if (cap > budget)
        cap = budget;
    if (!cap)
        return;

    const uint32_t origin_t = *fraction, origin_x = *x, origin_y = *y;
    uint32_t final_x, final_y;
    // The start and endpoint must both fit signed coordinates. The position
    // in between is then monotone, even for a negative velocity.
    uint32_t test_x, test_y;
    if (!same_clear_pixel(particle, origin_t, origin_x, origin_y, &test_x, &test_y) ||
        test_x != origin_x || test_y != origin_y)
        return;
    const uint32_t end_fraction = origin_t + cap * step;
    const int64_t end_x = (int64_t)(int32_t)particle->x +
        (((int64_t)(int32_t)particle->vx * end_fraction) >> 16);
    const int64_t end_y = (int64_t)(int32_t)particle->y +
        (((int64_t)(int32_t)particle->vy * end_fraction) >> 16);
    if (end_x < INT32_MIN || end_x > INT32_MAX || end_y < INT32_MIN || end_y > INT32_MAX)
        return;

    uint32_t run = cap;
    if (!same_clear_pixel(particle, end_fraction, origin_x, origin_y, &final_x, &final_y)) {
        if (!same_clear_pixel(particle, origin_t + step, origin_x, origin_y, &final_x, &final_y))
            return;
        uint32_t low = 1, high = cap - 1;
        while (low < high) {
            const uint32_t middle = low + (high - low + 1u) / 2u;
            if (same_clear_pixel(particle, origin_t + middle * step, origin_x, origin_y, &final_x, &final_y))
                low = middle;
            else
                high = middle - 1u;
        }
        run = low;
        if (!same_clear_pixel(particle, origin_t + run * step, origin_x, origin_y, &final_x, &final_y))
            return;
    }
    *fraction = origin_t + run * step;
    *x = final_x;
    *y = final_y;
    boundary->backedges += run;
    ++boundary->groups;
    boundary->skipped += run;
}

static void motion_core(FireMotion *particle, FireWorld *world, const FireMask *mask,
                        FireMotionBoundary *boundary)
{
    if (!particle->vx && !particle->vy &&
        read_point(mask, boundary, 0x0054fe50u, pixel(particle->x), pixel(particle->y) + 1)) {
        particle->vy = 0;
        particle->vx = 0;
        return;
    }
    if ((int32_t)world->activity_a >= -12)
        world->activity_a = 12;
    if ((int32_t)world->activity_b >= -12)
        world->activity_b = 12;
    particle->vx += world->wind;
    particle->vy += world->gravity * 2u;
    particle->vx += random_force(world);
    particle->vy += random_force(world);
    particle->vx = fixed_product(particle->vx, 0xe666u);
    particle->vy = fixed_product(particle->vy, 0xe666u);

    const uint32_t limit = 0xffdcu;
    const uint32_t old_step = 0x28fu;
    uint32_t step = old_step;
    if (world->rules >= 487) {
        const int32_t ax = (int32_t)absolute_bits(particle->vx);
        const int32_t ay = (int32_t)absolute_bits(particle->vy);
        const int32_t speed = ax > ay ? ax : ay;
        if (speed > 2) {
            const uint32_t candidate = (uint32_t)(((uint64_t)limit << 16) / (uint32_t)speed);
            if (candidate < step)
                step = candidate;
        }
    }
    boundary->stepped = true;
    boundary->computed_step = world->rules >= 487;
    boundary->step = step;

    uint32_t last_x = particle->x, last_y = particle->y;
    uint32_t fraction = 0;
    for (;;) {
        uint32_t next_x = coordinate(particle->x, fixed_product(particle->vx, fraction), world->rules);
        uint32_t next_y = coordinate(particle->y, fixed_product(particle->vy, fraction), world->rules);
        if (read_point(mask, boundary, 0x00550042u, pixel(next_x), pixel(next_y))) {
            particle->vx = 0;
            particle->vy = 0;
            particle->collided = 1;
            if (!observe_backedge(boundary))
                return;
            break;
        }
        extend_clear_span(particle, world->rules >= 487 ? step : old_step,
                          world->rules >= 487 ? limit : 0x10000u,
                          &fraction, &next_x, &next_y, boundary);
        last_x = next_x;
        last_y = next_y;
        if (world->rules >= 487) {
            if (fraction >= limit)
                break;
            fraction += step;
            if (fraction > limit)
                fraction = limit;
        } else {
            fraction += old_step;
            if (fraction > 0x10000u)
                break;
        }
        if (!observe_backedge(boundary))
            return;
    }
    boundary->last_clear_x = last_x;
    boundary->last_clear_y = last_y;
    if (particle->x == last_x && particle->y == last_y) {
        observe_backedge(boundary);
        return;
    }
    particle->y = last_y;
    particle->x = last_x;
    if (read_point(mask, boundary, 0x005500c4u, pixel(last_x), pixel(last_y) + 1)) {
        particle->vy = 0;
        particle->vx = 0;
    }
    boundary->moved = true;
}

bool fire_motion_boundary(FireMotion *particle, FireWorld *world,
                          const FireMask *mask, FireMotionBoundary *boundary)
{
    const uint32_t budget = boundary->backedges;
    *boundary = (FireMotionBoundary){0};
    boundary->backedges = budget;
    motion_core(particle, world, mask, boundary);
    return !boundary->outside && !boundary->poll_due;
}
