#pragma once

#include "Content/ContentTypes.h"
#include "Math/Math.h"

#include <string>
#include <vector>

namespace ok {

struct BarrierSegment {
    Vec3 a;
    Vec3 b;
};

struct TrackSample {
    Vec3 position;
    Vec3 forward;
    Vec3 right;
    f32 arc = 0.0f;
    f32 curvature = 0.0f;         // magnitude only (>= 0)
    f32 signedCurvature = 0.0f;   // + turns right, - turns left
};

struct TrackQuery {
    int segment = 0;
    f32 arc = 0.0f;
    f32 lateral = 0.0f;   // + means right of the centerline
    Vec3 nearest;         // closest point on the centerline
    Vec3 forward;
    Vec3 right;
    f32 distance = 0.0f;
};

// Runtime track built from a JSON centerline. Geometry generation lives in the
// game layer; physics only uses the analytic spline query so visual meshes can
// later be replaced by Blender exports without touching gameplay.
class Track {
public:
    bool build(const TrackDef& def, std::string& error);

    const TrackDef& def() const { return def_; }
    const std::vector<TrackSample>& samples() const { return samples_; }
    const std::vector<BarrierSegment>& barrierSegments() const { return barrierSegments_; }
    f32 length() const { return length_; }
    f32 halfWidth() const { return def_.width * 0.5f; }
    f32 barrierHalfWidth() const { return halfWidth() + def_.wallInset; }
    int sampleCount() const { return static_cast<int>(samples_.size()); }

    TrackQuery query(const Vec3& position) const;
    Vec3 pointAt(f32 arc) const;
    Vec3 forwardAt(f32 arc) const;
    Vec3 rightAt(f32 arc) const;

    // Signed angular difference between a yaw and the track direction at arc.
    f32 headingError(f32 arc, f32 yaw) const;

    int nearestSampleIndex(f32 arc) const;
    f32 curvatureAt(f32 arc) const;
    // Signed version: the AI needs to know which way a corner goes to pick an
    // apex and a drift side. `curvatureAt` stays positive for existing users.
    f32 signedCurvatureAt(f32 arc) const;

private:
    TrackDef def_;
    std::vector<TrackSample> samples_;
    std::vector<BarrierSegment> barrierSegments_;
    f32 length_ = 0.0f;
};

} // namespace ok
