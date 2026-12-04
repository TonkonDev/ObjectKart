#include "Gameplay/SkidMarks.h"

#include <cmath>
#include <vector>

namespace ok {

namespace {

// Darker than the asphalt, and translucent enough that overlapped marks do not
// turn into a black smear.
const Color kMarkColor(0.055f, 0.055f, 0.065f, 1.0f);
constexpr f32 kMarkHeight = 0.035f;

} // namespace

bool SkidMarks::init(Renderer& renderer, std::string& error)
{
    // A 1x1 white texel: the quad shader needs a valid texture, and the per
    // vertex colour does all the work.
    const u8 white[4] = {255, 255, 255, 255};
    markTexture_ = renderer.createTexture(white, 1, 1, TextureFilter::Nearest);
    if (markTexture_ == kInvalidTexture) {
        error = "failed to upload skid mark texture";
        return false;
    }
    return true;
}

void SkidMarks::shutdown(Renderer& renderer)
{
    if (markTexture_ != kInvalidTexture) {
        renderer.destroyTexture(markTexture_);
        markTexture_ = kInvalidTexture;
    }
    clear();
}

void SkidMarks::clear()
{
    count_ = 0;
    for (Trail& trail : trails_) {
        trail.has = false;
    }
}

void SkidMarks::update(f32 dt)
{
    if (dt <= 0.0f) return;
    for (int i = 0; i < count_;) {
        segments_[i].life -= dt;
        if (segments_[i].life <= 0.0f) {
            // Swap-remove keeps the pool compact without shifting the tail.
            segments_[i] = segments_[count_ - 1];
            --count_;
            continue;
        }
        ++i;
    }
}

void SkidMarks::addSegment(const Vec3& from, const Vec3& to)
{
    const f32 dx = to.x - from.x;
    const f32 dz = to.z - from.z;
    const f32 length2 = std::sqrt(dx * dx + dz * dz);
    if (length2 < 0.01f) return;

    // Width runs perpendicular to the direction of travel, so a sliding tyre
    // lays a ribbon that follows the arc instead of snapping between frames.
    const Vec3 side(dz / length2 * kHalfWidth, 0.0f, -dx / length2 * kHalfWidth);

    Segment segment;
    segment.a = Vec3(from.x + side.x, kMarkHeight, from.z + side.z);
    segment.b = Vec3(from.x - side.x, kMarkHeight, from.z - side.z);
    segment.c = Vec3(to.x - side.x, kMarkHeight, to.z - side.z);
    segment.d = Vec3(to.x + side.x, kMarkHeight, to.z + side.z);
    segment.life = kLifetime;

    if (count_ < kMaxSegments) {
        segments_[count_++] = segment;
        return;
    }

    // Full: recycle the oldest (most faded) quads so a long slide keeps its
    // newest rubber instead of going static.
    int oldest = 0;
    for (int i = 1; i < count_; ++i) {
        if (segments_[i].life < segments_[oldest].life) oldest = i;
    }
    segments_[oldest] = segment;
}

void SkidMarks::trackWheel(int trackIndex, const Vec3& position, bool emit)
{
    if (trackIndex < 0 || trackIndex >= kMaxTracks) return;
    Trail& trail = trails_[trackIndex];
    if (!emit) {
        trail.has = false;
        return;
    }

    const Vec3 wheel(position.x, 0.0f, position.z);
    if (!trail.has) {
        trail.last = wheel;
        trail.has = true;
        return;
    }

    const f32 dx = wheel.x - trail.last.x;
    const f32 dz = wheel.z - trail.last.z;
    if (dx * dx + dz * dz < kSegmentLength * kSegmentLength) return;
    addSegment(trail.last, wheel);
    trail.last = wheel;
}

void SkidMarks::render(Renderer& renderer)
{
    if (markTexture_ == kInvalidTexture || count_ == 0) return;
    for (int i = 0; i < count_; ++i) {
        const Segment& segment = segments_[i];
        const f32 fade = clampf(segment.life / kFadeTime, 0.0f, 1.0f);
        Color tint = kMarkColor;
        tint.a = 0.62f * fade;
        if (tint.a <= 0.01f) continue;
        renderer.drawWorldQuad(markTexture_, segment.a, segment.b, segment.c, segment.d, tint, false);
    }
}

} // namespace ok
