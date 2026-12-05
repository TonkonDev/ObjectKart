#pragma once

#include "Math/Math.h"

namespace ok {

// Perspective camera with cached basis vectors. Rendering backends only
// receive the view/projection matrices; gameplay uses the basis for billboards
// and follow-camera logic.
struct Camera {
    Vec3 eye{0, 5, -10};
    Vec3 target{0, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 forward{0, 0, 1};
    Vec3 right{1, 0, 0};
    Vec3 upView{0, 1, 0};

    f32 fovY = deg2rad(62.0f);
    f32 nearZ = 0.25f;
    f32 farZ = 400.0f;

    // Cached tangent of half the vertical FOV, used by sphereInView. Computed
    // once in setPerspective() so the per-object cull test avoids a tan() call
    // on platforms without hardware floating point (e.g. 3DS ARM9).
    f32 tanHalfFovY = 0.0f;

    Mat4 view;
    Mat4 projection;

    void lookAt(const Vec3& eyePos, const Vec3& targetPos);
    void setPerspective(f32 fovYRadians, f32 aspect, f32 nearZ_, f32 farZ_);
    void rebuild(f32 aspect);
};

// Conservative sphere-vs-frustum test used to skip drawing. A sphere counts as
// visible when any part of it can be inside the view, so a large kart or
// billboard whose origin slips off screen (or right in front of the camera)
// stays drawn instead of popping out while it is still on screen.
bool sphereInView(const Camera& camera, f32 aspect, const Vec3& center, f32 radius);

} // namespace ok
