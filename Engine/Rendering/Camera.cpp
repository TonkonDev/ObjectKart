#include "Rendering/Camera.h"

namespace ok {

void Camera::lookAt(const Vec3& eyePos, const Vec3& targetPos)
{
    eye = eyePos;
    target = targetPos;
    view = ok::lookAt(eye, target, Vec3(0, 1, 0));

    forward = normalize(target - eye);
    right = normalize(cross(forward, Vec3(0, 1, 0)));
    if (lengthSq(right) < 1e-6f) right = Vec3(1, 0, 0);
    upView = normalize(cross(right, forward));
}

void Camera::setPerspective(f32 fovYRadians, f32 aspect, f32 nearZ_, f32 farZ_)
{
    fovY = fovYRadians;
    nearZ = nearZ_;
    farZ = farZ_;
    projection = perspective(fovY, aspect, nearZ, farZ);
}

void Camera::rebuild(f32 aspect)
{
    lookAt(eye, target);
    setPerspective(fovY, aspect, nearZ, farZ);
}

} // namespace ok
