#include <cmath>
#include <algorithm>

#include "Camera.h"
#include "GLHeaders.h"

#include <QOpenGLFunctions>
#include <QtGui/QOpenGLContext>

namespace prs {

Camera::Camera() = default;

void Camera::orbit(float dx, float dy) {
    heading_ -= dx * 0.5f;
    pitch_   += dy * 0.5f;
    pitch_ = std::clamp(pitch_, -89.0f, 89.0f);
}

void Camera::pan(float right, float forward) {
    float hr = heading_ * static_cast<float>(M_PI) / 180.0f;
    Vec3f rightDir(std::cos(hr), std::sin(hr), 0.0f);
    Vec3f forwardDir(-std::sin(hr), std::cos(hr), 0.0f); // eye -> target, flattened
    target_ += rightDir * right + forwardDir * forward;
}

void Camera::zoom(float delta, float modelSize, const std::optional<Vec3f>& focus) {
    const float oldDist = distance_;
    const Vec3f oldEye  = eyePosition();
    const float wanted  = distance_ - delta * 0.1f * modelSize;
    distance_ = std::clamp(wanted, minDist_, maxDist_);

    // Shift the target by the same fraction the distance changed, so the focus point stays put on screen
    if (focus && oldDist > 0.0f)
        target_ += (*focus - target_) * (1.0f - distance_ / oldDist);

    // The orbit distance stops at minDist_, so carry the rest of the zoom forward instead
    // of stopping at the target. Moving along the eye -> focus ray keeps the focus put on screen.
    const float excess = minDist_ - wanted;
    if (excess > 0.0f) {
        Vec3f dir = (focus ? *focus : target_) - oldEye;
        if (dir.squaredNorm() < 1e-12f) dir = target_ - eyePosition();
        target_ += dir.normalized() * excess;
    }
}

void Camera::reset(float modelSize) {
    const float safeSize = (std::isfinite(modelSize) && modelSize > 1e-4f) ? modelSize : 1.0f;
    heading_  = 35.0f;
    pitch_    = 35.0f;
    distance_ = 2.5f * safeSize;
    target_   = Vec3f::Zero();
    minDist_  = std::max(1e-4f, 0.2f * safeSize);
    maxDist_  = std::max(minDist_, 5.0f * safeSize);
}

void Camera::setDistanceLimits(float minDist, float maxDist) {
    minDist_ = std::max(1e-4f, std::isfinite(minDist) ? minDist : 1e-4f);
    maxDist_ = std::max(minDist_, std::isfinite(maxDist) ? maxDist : minDist_);
    distance_ = std::clamp(std::isfinite(distance_) ? distance_ : minDist_, minDist_, maxDist_);
}

Vec3f Camera::eyePosition() const {
    float hr = heading_ * static_cast<float>(M_PI) / 180.0f;
    float pr = pitch_   * static_cast<float>(M_PI) / 180.0f;
    float x =  distance_ * std::sin(hr) * std::cos(pr);
    float y = -distance_ * std::cos(hr) * std::cos(pr);
    float z =  distance_ * std::sin(pr);
    return target_ + Vec3f(x, y, z);
}

void Camera::applyViewMatrix() const {
    Vec3f eye = eyePosition();
    glLoadIdentity();
    gluLookAt(eye.x(), eye.y(), eye.z(),
              target_.x(), target_.y(), target_.z(),
              0.0, 0.0, 1.0);
}

} // namespace prs
