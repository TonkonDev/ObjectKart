#include "TrackMesh.h"

#include "Rendering/MeshBuilder.h"

#include <cmath>

namespace ok {

namespace {

struct Rng {
    u32 state;
    explicit Rng(u32 seed) : state(seed ? seed : 1u) {}
    u32 next()
    {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    f32 range(f32 minValue, f32 maxValue)
    {
        const f32 t = static_cast<f32>(next() % 10000u) / 10000.0f;
        return minValue + (maxValue - minValue) * t;
    }
};

Color shade(const Color& c, f32 factor)
{
    return Color(clampf(c.r * factor, 0.0f, 1.0f), clampf(c.g * factor, 0.0f, 1.0f),
                 clampf(c.b * factor, 0.0f, 1.0f), c.a);
}

void addTree(MeshBuilder& builder, const Vec3& base, f32 scale, Rng& rng)
{
    const Color trunkColor(0.38f, 0.25f, 0.15f);
    const Color leaf = rng.range(0.0f, 1.0f) < 0.5f ? Color(0.16f, 0.45f, 0.22f)
                                                     : Color(0.24f, 0.55f, 0.24f);
    builder.addCylinderY(base + Vec3(0, 0.7f * scale, 0), 0.16f * scale, 0.7f * scale, 6, trunkColor);
    builder.addConeY(base + Vec3(0, 1.2f * scale, 0), 0.95f * scale, 2.0f * scale, 7, leaf);
    builder.addConeY(base + Vec3(0, 2.0f * scale, 0), 0.72f * scale, 1.7f * scale, 7,
                     shade(leaf, 1.1f));
}

void addRock(MeshBuilder& builder, const Vec3& base, f32 scale, Rng& rng)
{
    const Color color(0.48f, 0.49f, 0.52f);
    builder.addBox(base + Vec3(0, 0.28f * scale, 0), Vec3(0.55f * scale, 0.32f * scale, 0.42f * scale),
                   color);
    builder.addBox(base + Vec3(0.35f * scale, 0.18f * scale, 0.22f * scale),
                   Vec3(0.28f * scale, 0.2f * scale, 0.26f * scale), shade(color, 0.86f));
    (void)rng;
}

void addSign(MeshBuilder& builder, const Vec3& base, f32 yaw, const Color& color)
{
    const Color post(0.85f, 0.85f, 0.88f);
    builder.addBox(base + Vec3(0, 0.9f, 0), Vec3(0.06f, 0.9f, 0.06f), post);
    const Mat4 rotation = Mat4::rotationY(yaw) * Mat4::translation(base + Vec3(0, 1.6f, 0));
    builder.addBox(Vec3(0, 0, 0), Vec3(0.65f, 0.4f, 0.05f), color, rotation);
}

void addGrandstand(MeshBuilder& builder, const Vec3& base, f32 yaw, f32 length)
{
    const Mat4 transform = Mat4::rotationY(yaw) * Mat4::translation(base);
    const Color frame(0.50f, 0.51f, 0.56f);
    const Color roof(0.90f, 0.91f, 0.94f);
    const Color seats[2] = {Color(0.86f, 0.33f, 0.26f), Color(0.24f, 0.47f, 0.76f)};
    const int tiers = 3;
    const f32 depth = 1.15f;
    for (int i = 0; i < tiers; ++i) {
        const f32 height = 0.62f * static_cast<f32>(i + 1);
        const f32 z = depth * (static_cast<f32>(i) + 0.5f);
        builder.addBox(Vec3(0.0f, height * 0.5f, z),
                       Vec3(length * 0.5f, height * 0.5f, depth * 0.5f), frame, transform);
        builder.addBox(Vec3(0.0f, height + 0.10f, z),
                       Vec3(length * 0.5f - 0.3f, 0.10f, depth * 0.32f),
                       seats[i % 2], transform);
    }
    const f32 top = 0.62f * static_cast<f32>(tiers);
    builder.addBox(Vec3(0.0f, top + 2.0f, depth * 1.5f),
                   Vec3(length * 0.5f + 0.5f, 0.14f, depth * 2.4f), roof, transform);
    for (int side = -1; side <= 1; side += 2) {
        const f32 x = static_cast<f32>(side) * (length * 0.45f);
        builder.addBox(Vec3(x, top * 0.5f + 1.0f, depth * 1.5f),
                       Vec3(0.12f, top * 0.5f + 1.0f, 0.12f), frame, transform);
    }
}

// Stacked tyres mark the outside of every corner that needs braking.
void addTireStack(MeshBuilder& builder, const Vec3& base, Rng& rng)
{
    const int count = 2 + static_cast<int>(rng.range(0.0f, 2.6f));
    for (int i = 0; i < count; ++i) {
        const Color color = (i % 2 == 0) ? Color(0.16f, 0.16f, 0.18f)
                                        : Color(0.90f, 0.90f, 0.92f);
        builder.addCylinderY(base + Vec3(0.0f, 0.16f + 0.30f * static_cast<f32>(i), 0.0f),
                            0.42f, 0.15f, 6, color);
    }
}

void addLightTower(MeshBuilder& builder, const Vec3& base, f32 yaw, Rng& rng)
{
    const Color pole(0.62f, 0.63f, 0.68f);
    const Color lamp(1.0f, 0.93f, 0.72f);
    const f32 height = rng.range(6.5f, 8.5f);
    builder.addCylinderY(base + Vec3(0.0f, height * 0.5f, 0.0f), 0.10f, height * 0.5f, 6, pole);
    const Mat4 head = Mat4::rotationY(yaw) * Mat4::translation(base + Vec3(0.0f, height, 0.0f));
    builder.addBox(Vec3(0.0f, 0.0f, 0.55f), Vec3(0.85f, 0.22f, 0.30f), lamp, head);
    builder.addBox(Vec3(0.0f, 0.30f, 0.55f), Vec3(0.90f, 0.10f, 0.34f), Color(0.34f, 0.35f, 0.40f),
                   head);
}

// Banner arch spanning the road, used as a landmark mid-lap.
void addArch(MeshBuilder& builder, const Track& track, f32 arc, const Color& banner)
{
    const Vec3 center = track.pointAt(arc);
    const Vec3 right = track.rightAt(arc);
    const Vec3 forward = track.forwardAt(arc);
    const f32 half = track.barrierHalfWidth() + 1.4f;
    const Color pillar(0.85f, 0.85f, 0.90f);
    builder.addBox(center - right * half + Vec3(0.0f, 3.1f, 0.0f),
                   Vec3(0.24f, 3.1f, 0.24f), pillar);
    builder.addBox(center + right * half + Vec3(0.0f, 3.1f, 0.0f),
                   Vec3(0.24f, 3.1f, 0.24f), pillar);
    const Mat4 transform = Mat4::rotationY(std::atan2(forward.x, forward.z)) *
                           Mat4::translation(center + Vec3(0.0f, 6.2f, 0.0f));
    builder.addBox(Vec3(0.0f, 0.0f, 0.0f), Vec3(half + 0.3f, 0.55f, 0.22f), banner, transform);
}

void addFence(MeshBuilder& builder, const Vec3& base, const Vec3& direction, f32 length,
              const Color& color)
{
    const int posts = 4;
    for (int i = 0; i < posts; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(posts - 1);
        const Vec3 position = base + direction * (length * t);
        builder.addBox(position + Vec3(0, 0.45f, 0), Vec3(0.06f, 0.45f, 0.06f), color);
    }
    const Vec3 middle = base + direction * (length * 0.5f) + Vec3(0, 0.65f, 0);
    const f32 yaw = std::atan2(direction.x, direction.z);
    const Mat4 rotation = Mat4::rotationY(yaw + PI * 0.5f) * Mat4::translation(middle);
    builder.addBox(Vec3(0, 0, 0), Vec3(length * 0.5f, 0.05f, 0.04f), color, rotation);
}

} // namespace

bool buildTrackVisual(Renderer& renderer, const Track& track, TrackVisual& out, std::string& error)
{
    const std::vector<TrackSample>& samples = track.samples();
    if (samples.size() < 4) {
        error = "track has too few samples for geometry";
        return false;
    }

    const TrackDef& def = track.def();
    const f32 halfWidth = track.halfWidth();
    const f32 wallOffset = track.barrierHalfWidth();
    const int count = static_cast<int>(samples.size());

    MeshBuilder builder;
    const Vec3 up(0, 1, 0);

    // Ground plane so the world is not floating in the void.
    builder.addQuad(Vec3(-4000, -0.06f, -4000), Vec3(-4000, -0.06f, 4000),
                    Vec3(4000, -0.06f, 4000), Vec3(4000, -0.06f, -4000),
                    shade(def.grassColor, 0.72f), up);

    // Road ribbon.
    for (int i = 0; i < count; ++i) {
        const TrackSample& a = samples[i];
        const TrackSample& b = samples[(i + 1) % count];
        const Vec3 aL = a.position - a.right * halfWidth;
        const Vec3 aR = a.position + a.right * halfWidth;
        const Vec3 bL = b.position - b.right * halfWidth;
        const Vec3 bR = b.position + b.right * halfWidth;
        const Color road = (i / 4) % 2 == 0 ? def.roadColor : shade(def.roadColor, 1.06f);
        builder.addQuad(aL, aR, bR, bL, road, up);

        // Curb strips.
        for (int side = -1; side <= 1; side += 2) {
            const f32 sign = static_cast<f32>(side);
            const Vec3 aInner = a.position + a.right * (halfWidth * sign);
            const Vec3 bInner = b.position + b.right * (halfWidth * sign);
            const Vec3 aOuter = a.position + a.right * ((halfWidth + 0.85f) * sign);
            const Vec3 bOuter = b.position + b.right * ((halfWidth + 0.85f) * sign);
            const Color curb = (i / 2) % 2 == 0 ? def.curbColorA : def.curbColorB;
            builder.addQuad(aInner + Vec3(0, 0.012f, 0), bInner + Vec3(0, 0.012f, 0),
                            bOuter + Vec3(0, 0.012f, 0), aOuter + Vec3(0, 0.012f, 0), curb, up);
        }

        // Barrier walls.
        const f32 wallHeight = 1.15f;
        for (int side = -1; side <= 1; side += 2) {
            const f32 sign = static_cast<f32>(side);
            const Vec3 aBase = a.position + a.right * (wallOffset * sign);
            const Vec3 bBase = b.position + b.right * (wallOffset * sign);
            const Vec3 aTop = aBase + Vec3(0, wallHeight, 0);
            const Vec3 bTop = bBase + Vec3(0, wallHeight, 0);
            const Vec3 inward = -a.right * sign;
            const Color wall = (i / 4) % 2 == 0 ? def.wallColor : shade(def.wallColor, 0.82f);
            builder.addQuad(aBase, bBase, bTop, aTop, wall, inward);
            // White top strip for contrast.
            builder.addQuad(aTop, bTop, bTop + Vec3(0, 0.09f, 0), aTop + Vec3(0, 0.09f, 0),
                            Color(0.95f, 0.95f, 0.95f), up);
        }
    }

    // Start / finish line (checkered) at arc 0.
    {
        const TrackSample& start = samples[0];
        const int cells = 8;
        const f32 cellWidth = (halfWidth * 2.0f) / static_cast<f32>(cells);
        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < cells; ++col) {
                const f32 lateral = -halfWidth + cellWidth * (static_cast<f32>(col) + 0.5f);
                const f32 depth = 0.55f;
                const Vec3 center = start.position + start.right * lateral +
                                    start.forward * (0.55f + static_cast<f32>(row) * 1.1f);
                const Vec3 a = center - start.right * (cellWidth * 0.5f) - start.forward * depth;
                const Vec3 b = center + start.right * (cellWidth * 0.5f) - start.forward * depth;
                const Vec3 c = center + start.right * (cellWidth * 0.5f) + start.forward * depth;
                const Vec3 d = center - start.right * (cellWidth * 0.5f) + start.forward * depth;
                const Color color = (row + col) % 2 == 0 ? Color(0.96f, 0.96f, 0.96f)
                                                         : Color(0.12f, 0.12f, 0.14f);
                builder.addQuad(a + Vec3(0, 0.02f, 0), b + Vec3(0, 0.02f, 0),
                                c + Vec3(0, 0.02f, 0), d + Vec3(0, 0.02f, 0), color, up);
            }
        }
    }

    // Surface zones: painted patches so low-grip sections are readable.
    {
        for (const SurfaceZoneDef& zone : def.surfaceZones) {
            const f32 lo = maxf(-halfWidth, zone.lateralMin);
            const f32 hi = minf(halfWidth, zone.lateralMax);
            if (hi - lo < 0.2f) continue;
            const Color color = zone.surface == SurfaceType::Ice ? def.iceColor
                                : zone.surface == SurfaceType::Dirt ? def.dirtColor
                                : zone.surface == SurfaceType::Grass ? def.grassColor
                                                                    : def.roadColor;

            auto inRange = [&](f32 arc) {
                return zone.arcStart <= zone.arcEnd
                           ? (arc >= zone.arcStart && arc <= zone.arcEnd)
                           : (arc >= zone.arcStart || arc <= zone.arcEnd);
            };
            for (int i = 0; i < count; ++i) {
                const TrackSample& a = samples[i];
                if (!inRange(a.arc)) continue;
                const TrackSample& b = samples[(i + 1) % count];
                const Vec3 aL = a.position + a.right * lo + Vec3(0, 0.015f, 0);
                const Vec3 aR = a.position + a.right * hi + Vec3(0, 0.015f, 0);
                const Vec3 bL = b.position + b.right * lo + Vec3(0, 0.015f, 0);
                const Vec3 bR = b.position + b.right * hi + Vec3(0, 0.015f, 0);
                builder.addQuad(aL, aR, bR, bL, color, up);
            }
        }
    }

    // Boost pads: alternating stripes make them unmistakable.
    {
        for (const BoostPadDef& pad : def.boostPads) {
            const int stripes = 5;
            const f32 span = pad.halfLength * 2.0f;
            for (int s = 0; s < stripes; ++s) {
                const f32 t0 = static_cast<f32>(s) / static_cast<f32>(stripes);
                const f32 t1 = static_cast<f32>(s + 1) / static_cast<f32>(stripes);
                const f32 arcA = pad.arc - pad.halfLength + span * t0;
                const f32 arcB = pad.arc - pad.halfLength + span * t1;
                const Vec3 aCenter = track.pointAt(arcA);
                const Vec3 bCenter = track.pointAt(arcB);
                const Vec3 rightA = track.rightAt(arcA);
                const Vec3 rightB = track.rightAt(arcB);
                const Color color = s % 2 == 0 ? def.boostColorA : def.boostColorB;
                const Vec3 aL = aCenter + rightA * (pad.lateral - pad.halfWidth) + Vec3(0, 0.02f, 0);
                const Vec3 aR = aCenter + rightA * (pad.lateral + pad.halfWidth) + Vec3(0, 0.02f, 0);
                const Vec3 bL = bCenter + rightB * (pad.lateral - pad.halfWidth) + Vec3(0, 0.02f, 0);
                const Vec3 bR = bCenter + rightB * (pad.lateral + pad.halfWidth) + Vec3(0, 0.02f, 0);
                builder.addQuad(aL, aR, bR, bL, color, up);
            }
        }
    }

    // Start gantry.
    {
        const TrackSample& start = samples[0];
        const f32 lateral = halfWidth + 1.6f;
        const Vec3 left = start.position - start.right * lateral;
        const Vec3 right = start.position + start.right * lateral;
        const Color pillar(0.88f, 0.88f, 0.92f);
        const Color beam(0.20f, 0.55f, 0.85f);
        builder.addBox(left + Vec3(0, 2.4f, 0), Vec3(0.22f, 2.4f, 0.22f), pillar);
        builder.addBox(right + Vec3(0, 2.4f, 0), Vec3(0.22f, 2.4f, 0.22f), pillar);
        builder.addBox(start.position + Vec3(0, 4.7f, 0),
                       Vec3(lateral + 0.4f, 0.32f, 0.4f), beam);
    }

    // Scenery: deterministic, hugs the outside of the barriers. The passes run
    // from the horizon inwards so every section of the lap has something to
    // read at a glance instead of one row of identical trees.
    Rng rng(static_cast<u32>(def.scenerySeed) * 7919u + 13u);
    const f32 length = track.length();

    // Distant hills: a horizon, so the world does not end at the grass plane.
    {
        const Vec3 center(25.0f, 0.0f, -10.0f);
        const int hillCount = 14;
        for (int i = 0; i < hillCount; ++i) {
            const f32 angle = (static_cast<f32>(i) / static_cast<f32>(hillCount)) * PI * 2.0f;
            const f32 radius = 420.0f + rng.range(0.0f, 190.0f);
            const Vec3 base(center.x + std::cos(angle) * radius, 0.0f,
                            center.z + std::sin(angle) * radius);
            const f32 height = rng.range(55.0f, 125.0f);
            const Color hill = shade(Color(0.33f, 0.29f, 0.43f), rng.range(0.85f, 1.20f));
            builder.addConeY(base, height * 0.85f, height, 9, hill);
        }
    }

    // Grandstands along the start straight, one each side.
    {
        const f32 arcs[2] = {26.0f, 50.0f};
        const f32 sides[2] = {-1.0f, 1.0f};
        for (int i = 0; i < 2; ++i) {
            const Vec3 center = track.pointAt(arcs[i]);
            const Vec3 right = track.rightAt(arcs[i]);
            const Vec3 base = center + right * (sides[i] * (wallOffset + 4.4f));
            // Local +z of the stand faces back toward the road.
            const Vec3 facing = right * (sides[i] * -1.0f);
            addGrandstand(builder, base, std::atan2(facing.x, facing.z),
                          i == 0 ? 16.0f : 12.0f);
        }
    }

    // Light towers: one every twelfth of the lap, alternating sides, so the
    // circuit is lit (and readable) all the way round.
    {
        const int towerCount = 12;
        for (int i = 0; i < towerCount; ++i) {
            const f32 arc = (static_cast<f32>(i) + 0.5f) * (length / static_cast<f32>(towerCount));
            const f32 side = (i % 2 == 0) ? -1.0f : 1.0f;
            const Vec3 right = track.rightAt(arc);
            const Vec3 base = track.pointAt(arc) + right * (side * (wallOffset + 2.4f));
            const Vec3 facing = right * (side * -1.0f);
            addLightTower(builder, base, std::atan2(facing.x, facing.z), rng);
        }
    }

    // Tire stacks on the outside of every corner that actually needs braking.
    {
        int placed = 0;
        for (f32 arc = 4.0f; arc < length && placed < 40; arc += 7.0f) {
            const f32 curvature = track.signedCurvatureAt(arc);
            if (std::fabs(curvature) < 0.030f) continue;
            const f32 outside = curvature > 0.0f ? -1.0f : 1.0f;
            const Vec3 base = track.pointAt(arc) +
                              track.rightAt(arc) *
                                  (outside * (wallOffset + 1.5f + rng.range(0.0f, 1.2f)));
            addTireStack(builder, base, rng);
            ++placed;
        }
    }

    // Two banner arches over the road as landmarks: mid-lap and final sector.
    addArch(builder, track, length * 0.47f, Color(0.90f, 0.45f, 0.22f));
    addArch(builder, track, length * 0.86f, Color(0.24f, 0.48f, 0.82f));

    // Roadside props: mixed and clustered so the verge is not a single row.
    for (f32 arc = 4.0f; arc < length; arc += 12.0f) {
        const int index = track.nearestSampleIndex(arc);
        const TrackSample& sample = samples[static_cast<size_t>(index)];
        const int side = rng.range(0.0f, 1.0f) < 0.5f ? -1 : 1;
        const f32 distance = wallOffset + rng.range(3.0f, 16.0f);
        const Vec3 base = sample.position + sample.right * (distance * static_cast<f32>(side));
        const f32 choice = rng.range(0.0f, 1.0f);
        const f32 scale = rng.range(0.8f, 1.5f);
        if (choice < 0.58f) {
            addTree(builder, base, scale, rng);
        } else if (choice < 0.76f) {
            addRock(builder, base, scale, rng);
        } else if (choice < 0.86f) {
            const Vec3 direction = normalize(cross(sample.forward, up));
            addFence(builder, base, direction, 3.5f, Color(0.92f, 0.92f, 0.95f));
        } else {
            addSign(builder, base, std::atan2(-sample.forward.x, -sample.forward.z),
                    rng.range(0.0f, 1.0f) < 0.5f ? Color(0.9f, 0.25f, 0.2f)
                                                : Color(0.2f, 0.6f, 0.95f));
        }
        if (rng.range(0.0f, 1.0f) < 0.45f) {
            const Vec3 back = sample.position +
                              sample.right * ((distance + rng.range(6.0f, 10.0f)) *
                                              static_cast<f32>(side));
            addTree(builder, back, scale * rng.range(0.9f, 1.25f), rng);
        }
    }

    if (builder.empty()) {
        error = "track geometry builder produced no triangles";
        return false;
    }
    if (builder.vertexCount() > 60000) {
        error = "track geometry exceeds the shared vertex limit";
        return false;
    }

    out.mesh = renderer.createMesh(builder.data().vertices, builder.data().indices);
    if (out.mesh == kInvalidMesh) {
        error = "failed to upload track mesh";
        return false;
    }
    out.vertexCount = static_cast<int>(builder.vertexCount());
    out.triangleCount = static_cast<int>(builder.data().indices.size() / 3);
    return true;
}

} // namespace ok
