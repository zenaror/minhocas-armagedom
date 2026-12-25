// SPDX-License-Identifier: MPL-2.0
#include "camera.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace artillery {

Camera::Camera(int view_width, int view_height) : width_(view_width), height_(view_height) {
    if (view_width < 1 || view_height < 1) throw std::invalid_argument("invalid camera view");
    snap();
}

void Camera::resize(int view_width, int view_height) {
    if (view_width < 1 || view_height < 1) throw std::invalid_argument("invalid camera view");
    width_ = view_width;
    height_ = view_height;
    clamp();
}

void Camera::clamp() {
    // A view larger than the world is centred; otherwise it stays inside.
    const double max_x = world_width - width_, max_y = world_height - height_;
    x_ = max_x <= 0 ? max_x / 2 : std::clamp(x_, 0.0, max_x);
    y_ = max_y <= 0 ? max_y / 2 : std::clamp(y_, -static_cast<double>(sky_), max_y);
}

void Camera::pan(int dx, int dy) {
    if (!dx && !dy) return;
    tracking_ = false;
    x_ += dx;
    y_ += dy;
    clamp();
}

void Camera::follow(Vec2 target) {
    target_ = target;
    tracking_ = true;
}

void Camera::snap() {
    x_ = target_.x - width_ / 2.0;
    y_ = target_.y - height_ / 2.0;
    clamp();
}

void Camera::update(double seconds) {
    if (!tracking_ || seconds <= 0) return;
    const double step = 1.0 - std::pow(0.8, seconds / 0.02);
    x_ += (target_.x - width_ / 2.0 - x_) * step;
    y_ += (target_.y - height_ / 2.0 - y_) * step;
    clamp();
}

} // namespace artillery
