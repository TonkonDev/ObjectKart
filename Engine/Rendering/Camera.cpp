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
    tanHalfFovY = std::tan(fovY * 0.5f);
}

void Camera::rebuild(f32 aspect)
{
    lookAt(eye, target);
    setPerspective(fovY, aspect, nearZ, farZ);
}

bool sphereInView(const Camera& camera, f32 aspect, const Vec3& center, f32 radius)
{
    const Vec3 viewPos = camera.view.transformPoint(center);
    const f32 depth = -viewPos.z; // the view matrix looks down -z
    if (depth + radius < 0.0f) return false;        // fully behind the eye
    if (depth - radius > camera.farZ) return false; // past the far plane

    // Nearer than near+radius the sphere may straddle the near plane, so the
    // lateral extent is clamped wider instead of dropping the object.
    const f32 extent = depth < camera.nearZ + radius ? camera.nearZ + radius : depth;
    const f32 tanHalfFovY = camera.tanHalfFovY > 0.0f ? camera.tanHalfFovY
                                                      : std::tan(camera.fovY * 0.5f);
    const f32 tanHalfFovX = tanHalfFovY * (aspect > 0.0f ? aspect : 1.0f);
    if (std::fabs(viewPos.x) - radius > extent * tanHalfFovX) return false;
    if (std::fabs(viewPos.y) - radius > extent * tanHalfFovY) return false;
    return true;
}

} // namespace ok
