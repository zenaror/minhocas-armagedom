// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

namespace artillery {

// View onto the world, independent of the simulation: moving it never changes
// the match or its hash. view_width/height are in world pixels.
class Camera {
public:
    Camera(int view_width, int view_height);
    void resize(int view_width, int view_height);
    // Manual pan breaks automatic tracking, like the port's camera.
    void pan(int dx, int dy);
    void follow(Vec2 target);          // enable tracking and aim at target
    void track(bool enabled) { tracking_ = enabled; }
    void set_target(Vec2 target) { target_ = target; }
    bool tracking() const { return tracking_; }
    void update();                     // one frame of smoothing toward the target
    void snap();                       // jump to the target at once
    Vec2 origin() const { return {x_, y_}; }
    int view_width() const { return width_; }
    int view_height() const { return height_; }
    Vec2 to_world(double sx, double sy) const { return {x_ + sx, y_ + sy}; }
    Vec2 to_view(Vec2 w) const { return {w.x - x_, w.y - y_}; }

private:
    void clamp();
    int width_, height_;
    double x_ = 0, y_ = 0;
    Vec2 target_{world_width / 2.0, world_height / 2.0};
    bool tracking_ = true;
};

} // namespace artillery
