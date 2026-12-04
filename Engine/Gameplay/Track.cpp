#include "Gameplay/Track.h"

#include <cmath>

namespace ok {

namespace {

Vec3 catmullRom(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, f32 t)
{
    const f32 t2 = t * t;
    const f32 t3 = t2 * t;
    const f32 b0 = -0.5f * t3 + t2 - 0.5f * t;
    const f32 b1 = 1.5f * t3 - 2.5f * t2 + 1.0f;
    const f32 b2 = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
    const f32 b3 = 0.5f * t3 - 0.5f * t2;
    return p0 * b0 + p1 * b1 + p2 * b2 + p3 * b3;
}

f32 yawOf(const Vec3& forward) { return std::atan2(forward.x, forward.z); }

} // namespace

bool Track::build(const TrackDef& def, std::string& error)
{
    def_ = def;
    samples_.clear();
    length_ = 0.0f;

    const size_t count = def_.points.size();
    if (count < 3) {
        error = "track needs at least 3 centerline points";
        return false;
    }

    const int subdivisions = 12;
    const size_t total = count * static_cast<size_t>(subdivisions);

    // Sample positions first, then derive tangents from neighbors so the
    // curve stays smooth and closed.
    std::vector<Vec3> positions;
    positions.reserve(total);
    for (size_t i = 0; i < count; ++i) {
        const Vec3& p0 = def_.points[(i + count - 1) % count];
        const Vec3& p1 = def_.points[i];
        const Vec3& p2 = def_.points[(i + 1) % count];
        const Vec3& p3 = def_.points[(i + 2) % count];
        for (int s = 0; s < subdivisions; ++s) {
            const f32 t = static_cast<f32>(s) / static_cast<f32>(subdivisions);
            positions.push_back(catmullRom(p0, p1, p2, p3, t));
        }
    }

    samples_.resize(positions.size());
    f32 arc = 0.0f;
    for (size_t i = 0; i < positions.size(); ++i) {
        const size_t prev = (i + positions.size() - 1) % positions.size();
        const size_t next = (i + 1) % positions.size();
        TrackSample& sample = samples_[i];
        sample.position = positions[i];
        sample.forward = normalize(positions[next] - positions[prev]);
        if (lengthSq(sample.forward) < 1e-6f) sample.forward = Vec3(0, 0, 1);
        sample.right = normalize(cross(Vec3(0, 1, 0), sample.forward));
        sample.arc = arc;
        arc += ok::length(positions[next] - positions[i]);
    }
    length_ = arc;
    // Precompute barrier wall segments once: they never change at runtime and
    // the render path tests against them every frame.
    barrierSegments_.clear();
    barrierSegments_.reserve(samples_.size() * 2);
    const f32 bw = halfWidth() + def_.wallInset;
    for (size_t i = 0; i + 1 < samples_.size(); ++i) {
        for (int side = -1; side <= 1; side += 2) {
            BarrierSegment seg;
            seg.a = samples_[i].position + samples_[i].right * (static_cast<f32>(side) * bw);
            seg.b = samples_[i + 1].position + samples_[i + 1].right * (static_cast<f32>(side) * bw);
            barrierSegments_.push_back(seg);
        }
    }
    if (length_ < 10.0f) {
        error = "track centerline is too short";
        samples_.clear();
        barrierSegments_.clear();
        return false;
    }

    // Resolve lap-fraction pads/zones now that the arc length is known, so
    // content authors can place them without measuring the spline.
    for (BoostPadDef& pad : def_.boostPads) {
        if (pad.at >= 0.0f) pad.arc = std::fmod(pad.at, 1.0f) * length_;
    }
    for (SurfaceZoneDef& zone : def_.surfaceZones) {
        if (zone.atStart >= 0.0f) zone.arcStart = clampf(zone.atStart, 0.0f, 1.0f) * length_;
        if (zone.atEnd >= 0.0f) zone.arcEnd = clampf(zone.atEnd, 0.0f, 1.0f) * length_;
    }

    // Curvature from heading change per meter, using a 3-sample window.
    for (size_t i = 0; i < samples_.size(); ++i) {
        const size_t next = (i + 2) % samples_.size();
        const f32 ds = std::max(0.01f, samples_[next].arc - samples_[i].arc > 0.0f
                                            ? samples_[next].arc - samples_[i].arc
                                            : length_ + samples_[next].arc - samples_[i].arc);
        const f32 dYaw = wrapPi(yawOf(samples_[next].forward) -
                                yawOf(samples_[i].forward));
        samples_[i].curvature = std::fabs(dYaw) / ds;
        samples_[i].signedCurvature = dYaw / ds;
    }

    return true;
}

TrackQuery Track::query(const Vec3& position) const
{
    TrackQuery best;
    if (samples_.empty()) return best;

    f32 bestDistSq = 1e30f;
    const size_t n = samples_.size();
    for (size_t i = 0; i < n; ++i) {
        const TrackSample& a = samples_[i];
        const TrackSample& b = samples_[(i + 1) % n];
        const Vec3 ab = b.position - a.position;
        const f32 abLenSq = lengthSq(ab);
        f32 t = 0.0f;
        if (abLenSq > 1e-6f) {
            t = clampf(dot(position - a.position, ab) / abLenSq, 0.0f, 1.0f);
        }
        const Vec3 closest = a.position + ab * t;
        const f32 distSq = lengthSq(position - closest);
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            best.segment = static_cast<int>(i);
            const f32 segArc = (b.arc > a.arc) ? (b.arc - a.arc) : 0.0f;
            best.arc = a.arc + segArc * t;
            best.forward = normalize(lerp(a.forward, b.forward, t));
            best.right = normalize(cross(Vec3(0, 1, 0), best.forward));
            best.nearest = closest;
            best.lateral = dot(position - closest, best.right);
            best.distance = std::sqrt(distSq);
        }
    }
    return best;
}

Vec3 Track::pointAt(f32 arc) const
{
    if (samples_.empty()) return Vec3(0, 0, 0);
    arc = std::fmod(arc, length_);
    if (arc < 0.0f) arc += length_;

    // Find the sample pair surrounding `arc`.
    size_t lo = 0;
    size_t hi = samples_.size();
    while (lo + 1 < hi) {
        const size_t mid = (lo + hi) / 2;
        if (samples_[mid].arc <= arc) lo = mid;
        else hi = mid;
    }
    const TrackSample& a = samples_[lo];
    const TrackSample& b = samples_[(lo + 1) % samples_.size()];
    f32 segLen = b.arc - a.arc;
    if (segLen <= 0.0f) segLen += length_;
    const f32 t = segLen > 1e-6f ? (arc - a.arc) / segLen : 0.0f;
    return lerp(a.position, b.position, clampf(t, 0.0f, 1.0f));
}

Vec3 Track::forwardAt(f32 arc) const
{
    if (samples_.empty()) return Vec3(0, 0, 1);
    const int index = nearestSampleIndex(arc);
    return samples_[index].forward;
}

Vec3 Track::rightAt(f32 arc) const
{
    if (samples_.empty()) return Vec3(1, 0, 0);
    const int index = nearestSampleIndex(arc);
    return samples_[index].right;
}

int Track::nearestSampleIndex(f32 arc) const
{
    if (samples_.empty()) return 0;
    arc = std::fmod(arc, length_);
    if (arc < 0.0f) arc += length_;
    size_t lo = 0;
    size_t hi = samples_.size();
    while (lo + 1 < hi) {
        const size_t mid = (lo + hi) / 2;
        if (samples_[mid].arc <= arc) lo = mid;
        else hi = mid;
    }
    // Pick the closer of the two neighbors.
    const TrackSample& a = samples_[lo];
    const TrackSample& b = samples_[(lo + 1) % samples_.size()];
    f32 bArc = b.arc;
    if (bArc < a.arc) bArc += length_;
    f32 target = arc;
    if (target < a.arc) target += length_;
    return (std::fabs(target - a.arc) <= std::fabs(bArc - target))
               ? static_cast<int>(lo)
               : static_cast<int>((lo + 1) % samples_.size());
}

f32 Track::curvatureAt(f32 arc) const
{
    if (samples_.empty()) return 0.0f;
    return samples_[nearestSampleIndex(arc)].curvature;
}

f32 Track::signedCurvatureAt(f32 arc) const
{
    if (samples_.empty()) return 0.0f;
    return samples_[nearestSampleIndex(arc)].signedCurvature;
}

f32 Track::headingError(f32 arc, f32 yaw) const
{
    const Vec3 forward = forwardAt(arc);
    return wrapPi(yawOf(forward) - yaw);
}

} // namespace ok
