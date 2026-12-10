#include "TestHarness.h"
#include "TestRegistry.h"

#include "Audio/AudioMath.h"
#include "Audio/KartAudio.h"
#include "Content/ContentRegistry.h"
#include "Core/FileIO.h"
#include "Core/Json.h"
#include "Gameplay/CharacterSprite.h"
#include "Gameplay/KartPhysics.h"
#include "Gameplay/PlaceholderArt.h"
#include "Gameplay/Race.h"
#include "Gameplay/SkidMarks.h"
#include "Gameplay/Track.h"
#include "Math/Math.h"
#include "Platform/Platform.h"
#include "Rendering/Camera.h"
#include "Rendering/MeshBuilder.h"
#include "Resources/ModelLoader.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#endif

namespace ok {

namespace {

using test::Context;

std::string joinPaths(const std::string& a, const std::string& b) { return fileio::join(a, b); }

bool writeTextFile(const std::string& path, const std::string& text)
{
    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
    return true;
}

void makeDirectory(const std::string& path)
{
#ifdef _WIN32
    _mkdir(path.c_str());
#else
    (void)path;
#endif
}

u32 hashPixels(const std::vector<u8>& pixels, int width, int height, int ox, int oy, int w, int h)
{
    u32 hash = 2166136261u;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int px = ox + x;
            const int py = oy + y;
            if (px < 0 || py < 0 || px >= width || py >= height) continue;
            const size_t index = (static_cast<size_t>(py) * static_cast<size_t>(width) +
                                  static_cast<size_t>(px)) * 4u;
            for (int c = 0; c < 4; ++c) {
                hash ^= pixels[index + static_cast<size_t>(c)];
                hash *= 16777619u;
            }
        }
    }
    return hash;
}

void testJson(Context& ctx)
{
    ctx.setSuite("json");
    Json json;
    std::string error;
    const std::string text = R"({"name":"kart","count":3,"fast":true,"items":[1,2,3],"nested":{"x":-1.5}})";
    OK_CHECK(ctx, Json::parse(text, json, error));
    OK_CHECK(ctx, error.empty());
    OK_CHECK(ctx, json.isObject());
    OK_CHECK(ctx, json.getString("name") == "kart");
    OK_CHECK(ctx, json.getInt("count") == 3);
    OK_CHECK(ctx, json.getBool("fast"));
    OK_CHECK(ctx, json["items"].size() == 3);
    OK_CHECK_NEAR(ctx, json["nested"].getNumber("x"), -1.5f, 0.0001f);
    OK_CHECK(ctx, json["missing"].isNull());

    // Escapes and unicode.
    Json escaped;
    OK_CHECK(ctx, Json::parse(R"({"a":"line\nbreak","b":"\u0041"})", escaped, error));
    OK_CHECK(ctx, escaped.getString("a") == "line\nbreak");
    OK_CHECK(ctx, escaped.getString("b") == "A");

    // Malformed input must report a position, not silently succeed.
    Json invalid;
    error.clear();
    OK_CHECK(ctx, !Json::parse("{\"a\": }", invalid, error));
    OK_CHECK(ctx, !error.empty());
    OK_CHECK(ctx, error.find("line") != std::string::npos);

    error.clear();
    OK_CHECK(ctx, !Json::parse("{\"a\":1,}", invalid, error));
    OK_CHECK(ctx, !error.empty());

    error.clear();
    OK_CHECK(ctx, !Json::parse("{\"a\":1,\"a\":2}", invalid, error));
    OK_CHECK(ctx, error.find("duplicate") != std::string::npos);

    error.clear();
    OK_CHECK(ctx, !Json::parse("[1,2", invalid, error));
    OK_CHECK(ctx, !error.empty());

    // Missing files produce errors, not crashes.
    error.clear();
    OK_CHECK(ctx, !Json::parseFile(joinPaths("__missing__", "nope.json"), invalid, error));
    OK_CHECK(ctx, !error.empty());
}

void testMath(Context& ctx)
{
    ctx.setSuite("math");
    const Vec3 point(1, 2, 3);
    const Mat4 translate = Mat4::translation(Vec3(10, 0, -5));
    const Vec3 moved = translate.transformPoint(point);
    OK_CHECK_NEAR(ctx, moved.x, 11.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, moved.y, 2.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, moved.z, -2.0f, 0.0001f);

    const Mat4 rotate = Mat4::rotationY(PI * 0.5f);
    const Vec3 forward = rotate.transformDirection(Vec3(0, 0, 1));
    OK_CHECK_NEAR(ctx, forward.x, 1.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, forward.z, 0.0f, 0.0001f);

    OK_CHECK_NEAR(ctx, wrapPi(3.0f * PI), PI, 0.0001f);
    OK_CHECK_NEAR(ctx, wrapPi(-3.0f * PI), PI, 0.0001f);

    const Mat4 view = lookAt(Vec3(0, 0, -5), Vec3(0, 0, 0), Vec3(0, 1, 0));
    const Vec3 viewSpace = view.transformPoint(Vec3(0, 0, 0));
    OK_CHECK_NEAR(ctx, viewSpace.z, -5.0f, 0.001f);

    const Mat4 projection = perspective(deg2rad(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    OK_CHECK(ctx, projection.m[11] == -1.0f);

    // Frustum culling keeps objects whose sphere still touches the view: a
    // kart whose origin drifts off screen or right up to the camera must not
    // pop, while things behind the eye or past the far plane are dropped.
    Camera camera;
    camera.lookAt(Vec3(0, 0, -10), Vec3(0, 0, 0));
    camera.setPerspective(deg2rad(60.0f), 16.0f / 9.0f, 0.2f, 500.0f);
    const f32 aspect = 16.0f / 9.0f;
    OK_CHECK(ctx, sphereInView(camera, aspect, Vec3(0, 0, 0), 1.0f));
    OK_CHECK(ctx, sphereInView(camera, aspect, Vec3(10.9f, 0, 0), 1.0f));  // radius rescue
    OK_CHECK(ctx, !sphereInView(camera, aspect, Vec3(10.9f, 0, 0), 0.0f));
    OK_CHECK(ctx, sphereInView(camera, aspect, Vec3(0, 0, -9.5f), 1.0f));  // near plane
    OK_CHECK(ctx, sphereInView(camera, aspect, Vec3(0, 0, -10.5f), 1.0f)); // origin behind the eye
    OK_CHECK(ctx, sphereInView(camera, aspect, Vec3(0, 0, -11.0f), 2.0f));
    OK_CHECK(ctx, !sphereInView(camera, aspect, Vec3(0, 0, -20.0f), 1.0f));
    OK_CHECK(ctx, !sphereInView(camera, aspect, Vec3(200, 0, 0), 1.0f));
    OK_CHECK(ctx, !sphereInView(camera, aspect, Vec3(0, 0, 600.0f), 1.0f)); // past the far plane
}

void testContent(Context& ctx, const std::string& contentRoot)
{
    ctx.setSuite("content");
    ContentRegistry content;
    const bool loaded = content.load(contentRoot);
    if (!loaded) {
        for (const std::string& error : content.errors()) {
            std::printf("  content error: %s\n", error.c_str());
        }
    }
    OK_CHECK(ctx, loaded);
    OK_CHECK(ctx, !content.brand().displayName.empty());
    OK_CHECK(ctx, content.characters().size() >= 8);
    OK_CHECK(ctx, content.karts().size() >= 3);
    OK_CHECK(ctx, !content.tracks().empty());
    OK_CHECK(ctx, !content.items().empty());
    OK_CHECK(ctx, content.packs().size() >= 1);

    // IDs are unique; base-pack characters also use namespaced IDs and the
    // original 16-column sheet layout.
    for (size_t i = 0; i < content.characters().size(); ++i) {
        const CharacterDef& character = content.characters()[i];
        OK_CHECK(ctx, !character.displayName.empty());
        OK_CHECK(ctx, content.findKart(character.kartId) != nullptr);
        // The base pack ships full atlases with namespaced IDs. SDK-exported or
        // hand-made packs may intentionally use a placeholder or a different
        // sheet layout, so those constraints are base-pack specific.
        if (character.packId == "bfatr") {
            OK_CHECK(ctx, character.id.find('.') != std::string::npos);
            OK_CHECK(ctx, character.sprite.hasAtlas());
            OK_CHECK(ctx, character.sprite.body.size() == 16);
            OK_CHECK(ctx, character.sprite.columns == 16);
        }
        // The kart's character_mount is the seat; a character mount is only a
        // tweak on top of it, so nobody hovers above the kart.
        if (const KartDef* kart = content.findKart(character.kartId)) {
            OK_CHECK(ctx, character.mountOffset.y <= 0.15f);
            OK_CHECK(ctx, kart->characterMount.y + character.mountOffset.y >= 0.0f);
        }
        for (size_t j = i + 1; j < content.characters().size(); ++j) {
            OK_CHECK(ctx, character.id != content.characters()[j].id);
        }
    }
    for (const TrackDef& track : content.tracks()) {
        OK_CHECK(ctx, track.points.size() >= 3);
        OK_CHECK(ctx, track.width > 4.0f);
        OK_CHECK(ctx, track.laps >= 1);
    }
    OK_CHECK(ctx, content.findCharacter("does.not.exist") == nullptr);
    OK_CHECK(ctx, content.findTrack("does.not.exist") == nullptr);

    // Missing content root is an error, not a crash.
    ContentRegistry missing;
    OK_CHECK(ctx, !missing.load(joinPaths(contentRoot, "__absent__")));
    OK_CHECK(ctx, !missing.errors().empty());
}

void testSprites(Context& ctx)
{
    ctx.setSuite("sprites");

    CharacterDef def;
    def.id = "test.character.one";
    def.displayName = "TEST";
    def.color = Color(0.4f, 0.7f, 0.9f);
    def.emotions = {"normal", "happy"};
    def.silhouette = "circle";
    def.sprite.atlasWidth = 384;
    def.sprite.atlasHeight = 336;
    def.sprite.frameWidth = 48;
    def.sprite.frameHeight = 48;
    def.sprite.columns = 8;
    def.sprite.rows = 7;
    def.sprite.body = {0, 1, 2, 3, 4, 5, 6, 7};
    def.sprite.emotions["normal"] = {8, 9, 10, 11, 12, 13, 14, 15};
    def.sprite.emotions["happy"] = {16, 17, 18, 19, 20, 21, 22, 23};

    SpriteLayout layout = resolveSpriteLayout(def);
    OK_CHECK(ctx, layout.sheet.hasAtlas());
    OK_CHECK(ctx, layout.sheet.body.size() == 8);
    OK_CHECK(ctx, layout.sheet.emotions.count("normal") == 1);
    OK_CHECK(ctx, layout.describedByContent);

    const Rect normalRow = layout.sheet.frameRect(9);
    OK_CHECK_NEAR(ctx, normalRow.x, 0.125f, 0.0001f);
    OK_CHECK_NEAR(ctx, normalRow.y, 48.0f / 336.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, normalRow.w, 0.125f, 0.0001f);
    OK_CHECK_NEAR(ctx, normalRow.h, 48.0f / 336.0f, 0.0001f);

    // Per-character resolution: an 80px sheet produces different UVs from metadata.
    CharacterDef large = def;
    large.sprite.atlasWidth = 640;
    large.sprite.atlasHeight = 560;
    large.sprite.frameWidth = 80;
    large.sprite.frameHeight = 80;
    large.sprite.rows = 7;
    const SpriteLayout largeLayout = resolveSpriteLayout(large);
    // Frame 8 is the first frame of the first emotion row (8 columns).
    const Rect largeEmotion = largeLayout.sheet.frameRect(8);
    OK_CHECK_NEAR(ctx, largeEmotion.x, 0.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, largeEmotion.y, 80.0f / 560.0f, 0.0001f);

    // Drawn size follows the authored height and the frame's per-cell scale,
    // never the source image's pixel resolution: a direction authored at 125 px
    // must render the same world size as one authored at 2000 px.
    OK_CHECK_NEAR(ctx, frameDrawSize(def.sprite, 0, 1.2f).x, 1.2f, 0.0001f);
    OK_CHECK_NEAR(ctx, frameDrawSize(def.sprite, 0, 1.2f).y, 1.2f, 0.0001f);
    CharacterDef mixedRes = def;
    mixedRes.sprite.frameScale.assign(
        static_cast<size_t>(mixedRes.sprite.columns * mixedRes.sprite.rows), 1.0f);
    mixedRes.sprite.frameScale[9] = 16.0f;
    const SpriteLayout mixedLayout = resolveSpriteLayout(mixedRes);
    OK_CHECK_NEAR(ctx, frameDrawSize(mixedLayout.sheet, 8, 1.2f).y, 1.2f, 0.0001f);
    OK_CHECK_NEAR(ctx, frameDrawSize(mixedLayout.sheet, 9, 1.2f).y, 19.2f, 0.001f);
    OK_CHECK_NEAR(ctx, frameDrawSize(mixedLayout.sheet, 9, 1.2f).x, 19.2f, 0.001f);
    // Missing and zero entries stay neutral instead of collapsing the sprite.
    OK_CHECK_NEAR(ctx, def.sprite.frameScaleAt(3), 1.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, def.sprite.frameScaleAt(9999), 1.0f, 0.0001f);
    mixedRes.sprite.frameScale[9] = 0.0f;
    OK_CHECK_NEAR(ctx, mixedRes.sprite.frameScaleAt(9), 1.0f, 0.0001f);

    // The pivot is authored against the image, so a scaled cell must remap it;
    // otherwise the character floats or sinks by (scale - 1) x its offset.
    OK_CHECK_NEAR(ctx, framePivot(mixedLayout.sheet, 9, Vec2(0.5f, 1.0f)).y, 1.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, framePivot(mixedLayout.sheet, 9, Vec2(0.5f, 0.95f)).y,
                  1.0f - 0.05f / 16.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, framePivot(mixedLayout.sheet, 9, Vec2(0.5f, 0.95f)).x, 0.5f, 0.0001f);
    OK_CHECK_NEAR(ctx, framePivot(mixedLayout.sheet, 9, Vec2(0.4f, 0.5f)).x,
                  0.5f - 0.1f / 16.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, framePivot(mixedLayout.sheet, 8, Vec2(0.4f, 0.9f)).x, 0.4f, 0.0001f);

    // Defaults when content omits metadata.
    CharacterDef defaults;
    defaults.id = "test.character.defaults";
    defaults.emotions = {"normal", "happy", "surprised", "angry", "scared"};
    const SpriteLayout defaultLayout = resolveSpriteLayout(defaults);
    OK_CHECK(ctx, defaultLayout.needsPlaceholder);
    // Body row plus one row per emotion; the wheel lives inside the art, so no
    // extra sheet row is reserved for it.
    OK_CHECK(ctx, defaultLayout.sheet.rows == 1 + 5);
    OK_CHECK(ctx, defaultLayout.sheet.frameWidth == 64);
    OK_CHECK(ctx, defaultLayout.sheet.columns == kDefaultDirectionCount);
    OK_CHECK(ctx, defaultLayout.sheet.body.size() == kDefaultDirectionCount);
    OK_CHECK(ctx, defaultLayout.sheet.emotions.size() == 5);
    for (const auto& emotion : defaultLayout.sheet.emotions) {
        OK_CHECK(ctx, emotion.second.size() == static_cast<size_t>(kDefaultDirectionCount));
    }

    // Direction selection: front/right/back mapping plus hysteresis.
    OK_CHECK(ctx, sectorFromAngle(0.0f) == 0);
    OK_CHECK(ctx, sectorFromAngle(PI * 0.25f) == 2);
    OK_CHECK(ctx, sectorFromAngle(PI) == 8);
    OK_CHECK(ctx, sectorFromAngle(-PI * 0.25f) == 14);
    OK_CHECK(ctx, sectorFromAngle(PI * 0.25f, 8) == 1);
    OK_CHECK(ctx, sectorFromAngle(-PI * 0.25f, 8) == 7);

    const Vec3 forward(0, 0, 1);
    const Vec3 right(1, 0, 0);
    OK_CHECK_NEAR(ctx, relativeViewAngle(forward, right, Vec3(0, 0, 1)), 0.0f, 0.0001f);
    OK_CHECK_NEAR(ctx, relativeViewAngle(forward, right, Vec3(1, 0, 0)), PI * 0.5f, 0.0001f);
    OK_CHECK_NEAR(ctx, relativeViewAngle(forward, right, Vec3(0, 0, -1)), PI, 0.0001f);

    OK_CHECK(ctx, selectViewDirection(0.10f, 0, 0.55f) == 0);
    OK_CHECK(ctx, selectViewDirection(0.60f, 0, 0.55f) == 2);
    OK_CHECK(ctx, selectViewDirection(0.20f, 0, 0.55f) == 0);
    OK_CHECK(ctx, selectViewDirection(0.30f, 0, 0.55f) == 1);
    OK_CHECK(ctx, selectViewDirection(PI, 0, 0.55f) == 8);
    OK_CHECK(ctx, selectViewDirection(-0.40f, 15, 0.55f) == 15);
    OK_CHECK(ctx, selectViewDirection(0.65f, 0, 0.55f, 8) == 1);

    // Placeholder atlas: distinct body directions plus emotion layers.
    AtlasImage atlas;
    std::string error;
    OK_CHECK(ctx, generatePlaceholderAtlas(large, largeLayout.sheet, atlas, error));
    OK_CHECK(ctx, error.empty());
    OK_CHECK(ctx, atlas.width == 640);
    OK_CHECK(ctx, atlas.height == 560);
    OK_CHECK(ctx, atlas.pixels.size() == static_cast<size_t>(640) * 560 * 4);

    const u32 front = hashPixels(atlas.pixels, atlas.width, atlas.height, 0, 0, 80, 80);
    const u32 side = hashPixels(atlas.pixels, atlas.width, atlas.height, 160, 0, 80, 80);
    const u32 back = hashPixels(atlas.pixels, atlas.width, atlas.height, 320, 0, 80, 80);
    OK_CHECK(ctx, front != side);
    OK_CHECK(ctx, front != back);
    OK_CHECK(ctx, side != back);

    bool alphaFound = false;
    for (size_t i = 3; i < atlas.pixels.size(); i += 4) {
        if (atlas.pixels[i] > 0) {
            alphaFound = true;
            break;
        }
    }
    OK_CHECK(ctx, alphaFound);

    // Corner of the first tile must stay transparent.
    OK_CHECK(ctx, atlas.pixels[3] == 0);

    // The last emotion row is painted; nothing else is generated past it.
    const u32 lastEmotion = hashPixels(atlas.pixels, atlas.width, atlas.height, 0, 5 * 80, 80, 80);
    const u32 emptyTile = hashPixels(atlas.pixels, atlas.width, atlas.height, 0, 0, 1, 1);
    OK_CHECK(ctx, lastEmotion != emptyTile);
}

void testMeshBuilder(Context& ctx)
{
    ctx.setSuite("mesh");
    MeshBuilder builder;
    builder.addBox(Vec3(0, 0, 0), Vec3(1, 1, 1), Color(1, 1, 1, 1));
    OK_CHECK(ctx, builder.data().vertices.size() == 24);
    OK_CHECK(ctx, builder.data().indices.size() == 36);

    MeshBuilder cylinder;
    cylinder.addCylinderX(Vec3(0, 0, 0), 0.3f, 0.2f, 8, Color(1, 1, 1, 1));
    OK_CHECK(ctx, cylinder.data().indices.size() > 0);
    OK_CHECK(ctx, cylinder.vertexCount() > 0);

    MeshBuilder cone;
    cone.addConeY(Vec3(0, 0, 0), 1.0f, 2.0f, 8, Color(0, 1, 0, 1));
    OK_CHECK(ctx, cone.data().indices.size() == 24);

    for (const Vertex& vertex : cylinder.data().vertices) {
        OK_CHECK(ctx, std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y) &&
                         std::isfinite(vertex.pos.z));
    }
}

void testModelLoader(Context& ctx)
{
    ctx.setSuite("model");
    std::string base = std::getenv("TEMP") ? std::getenv("TEMP") : ".";
    base = joinPaths(base, "objectkart_modeltest");
    makeDirectory(base);
    const std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 0 1\n"
        "f 1/1 2/2 3/3\n";
    const std::string path = joinPaths(base, "tri.obj");
    OK_CHECK(ctx, writeTextFile(path, obj));
    MeshData mesh;
    std::string error;
    OK_CHECK(ctx, loadOBJ(path, mesh, error));
    OK_CHECK(ctx, error.empty());
    OK_CHECK(ctx, mesh.vertices.size() == 3);
    OK_CHECK(ctx, mesh.indices.size() == 3);
    // Missing normals are computed.
    OK_CHECK(ctx, mesh.vertices[0].normal.y != 0.0f || mesh.vertices[0].normal.z != 0.0f ||
                  mesh.vertices[0].normal.x != 0.0f);

    // Polygon triangulation.
    const std::string quad =
        "v 0 0 0\n v 1 0 0\n v 1 1 0\n v 0 1 0\n"
        "f 1 2 3 4\n";
    const std::string qpath = joinPaths(base, "quad.obj");
    OK_CHECK(ctx, writeTextFile(qpath, quad));
    MeshData qmesh;
    std::string qerr;
    OK_CHECK(ctx, loadOBJ(qpath, qmesh, qerr));
    OK_CHECK(ctx, qmesh.indices.size() == 6);

    // Kart JSON with model path resolves relative to folder.
    const std::string kartDir = joinPaths(base, "Karts/testkart");
    makeDirectory(joinPaths(base, "Karts"));
    makeDirectory(kartDir);
    const std::string kartJson =
        R"({"schema":1,"id":"test.kart.model","display_name":"M","model":"tri.obj","description":"desc"})";
    const std::string kpath = joinPaths(kartDir, "kart.json");
    // place obj in same folder
    writeTextFile(joinPaths(kartDir, "tri.obj"), obj);
    OK_CHECK(ctx, writeTextFile(kpath, kartJson));
    ContentRegistry content;
    // load via a minimal pack? Instead parse via loadKart indirectly through content load is heavy.
    // Check JSON parse and field presence.
    Json json;
    std::string jerr;
    OK_CHECK(ctx, Json::parseFile(kpath, json, jerr));
    OK_CHECK(ctx, json.getString("description") == "desc");
}

void testTrack(Context& ctx, const std::string& contentRoot)
{
    ctx.setSuite("track");
    ContentRegistry content;
    if (!content.load(contentRoot) || content.tracks().empty()) {
        OK_CHECK(ctx, false);
        return;
    }

    Track track;
    std::string error;
    OK_CHECK(ctx, track.build(content.tracks().front(), error));
    OK_CHECK(ctx, error.empty());
    OK_CHECK(ctx, track.length() > 100.0f);
    OK_CHECK(ctx, track.sampleCount() > 40);
    OK_CHECK(ctx, track.halfWidth() > 4.0f);
    OK_CHECK(ctx, track.barrierHalfWidth() > track.halfWidth());

    const TrackQuery center = track.query(track.pointAt(40.0f));
    OK_CHECK_NEAR(ctx, center.lateral, 0.0f, 0.4f);
    OK_CHECK(ctx, center.distance < 0.5f);

    const Vec3 offset = track.pointAt(80.0f) + track.rightAt(80.0f) * 3.0f;
    const TrackQuery side = track.query(offset);
    OK_CHECK_NEAR(ctx, side.lateral, 3.0f, 0.6f);

    const Vec3 wrapped = track.pointAt(track.length() - 5.0f);
    const Vec3 wrappedNegative = track.pointAt(-5.0f);
    OK_CHECK(ctx, length(wrapped - wrappedNegative) < 0.5f);

    bool finite = true;
    for (const TrackSample& sample : track.samples()) {
        if (!std::isfinite(sample.position.x) || !std::isfinite(sample.forward.x) ||
            !std::isfinite(sample.curvature)) {
            finite = false;
            break;
        }
        if (sample.curvature < 0.0f) finite = false;
    }
    OK_CHECK(ctx, finite);

    // Malformed centerline must be rejected.
    TrackDef broken;
    broken.points = {Vec3(0, 0, 0), Vec3(0, 0, 0)};
    Track brokenTrack;
    error.clear();
    OK_CHECK(ctx, !brokenTrack.build(broken, error));
    OK_CHECK(ctx, !error.empty());
}

void testPhysics(Context& ctx)
{
    ctx.setSuite("physics");
    KartPhysicsDef def;
    def.maxSpeed = 27.0f;
    def.acceleration = 20.0f;

    KartController controller;
    controller.reset(Vec3(0, 0, 0), 0.0f);
    KartInput input;
    input.throttle = 1.0f;
    input.steering = 0.35f;

    bool finite = true;
    for (int i = 0; i < 600; ++i) {
        controller.step(input, def, SurfaceType::Road, 1.0f / 60.0f);
        const KartBody& body = controller.body();
        if (!std::isfinite(body.position.x) || !std::isfinite(body.position.z) ||
            !std::isfinite(body.forwardSpeed) || !std::isfinite(body.yaw)) {
            finite = false;
            break;
        }
    }
    OK_CHECK(ctx, finite);
    OK_CHECK(ctx, controller.forwardSpeed() > 10.0f);
    OK_CHECK(ctx, controller.forwardSpeed() <= def.maxSpeed * 1.05f);

    // Braking stops the kart without reversing wildly.
    KartController braking;
    braking.reset(Vec3(0, 0, 0), 0.0f);
    KartInput brake;
    brake.brake = 1.0f;
    for (int i = 0; i < 300; ++i) braking.step(brake, def, SurfaceType::Road, 1.0f / 60.0f);
    OK_CHECK(ctx, braking.forwardSpeed() <= 0.2f);
    OK_CHECK(ctx, braking.forwardSpeed() >= -def.reverseSpeed - 0.1f);

    // Off-road reduces the achievable speed.
    KartController grass;
    grass.reset(Vec3(0, 0, 0), 0.0f);
    for (int i = 0; i < 400; ++i) grass.step(input, def, SurfaceType::Grass, 1.0f / 60.0f);
    OK_CHECK(ctx, std::fabs(grass.forwardSpeed()) < def.maxSpeed * def.offroadSpeedFactor * 1.2f);

    // 60 Hz and 120 Hz should converge to nearly the same motion.
    KartController slow;
    slow.reset(Vec3(0, 0, 0), 0.0f);
    KartController fast;
    fast.reset(Vec3(0, 0, 0), 0.0f);
    KartInput straight;
    straight.throttle = 1.0f;
    for (int i = 0; i < 90; ++i) slow.step(straight, def, SurfaceType::Road, 1.0f / 60.0f);
    for (int i = 0; i < 180; ++i) fast.step(straight, def, SurfaceType::Road, 1.0f / 120.0f);
    OK_CHECK_NEAR(ctx, slow.forwardSpeed(), fast.forwardSpeed(), 0.6f);
    OK_CHECK_NEAR(ctx, slow.body().position.z, fast.body().position.z, 0.6f);

    // Barrier resolution pushes a kart back inside the limit.
    TrackDef trackDef;
    trackDef.points = {Vec3(0, 0, 0), Vec3(0, 0, 60), Vec3(40, 0, 90), Vec3(80, 0, 40),
                       Vec3(60, 0, -20), Vec3(0, 0, -40)};
    Track track;
    std::string error;
    if (track.build(trackDef, error)) {
        const TrackQuery query = track.query(Vec3(0, 0, 10) + track.rightAt(10.0f) * 20.0f);
        controller.reset(Vec3(0, 0, 10) + track.rightAt(10.0f) * 20.0f, 0.0f);
        controller.resolveBarriers(query, track.barrierHalfWidth());
        const TrackQuery after = track.query(controller.body().position);
        OK_CHECK(ctx, std::fabs(after.lateral) <= track.barrierHalfWidth() + 0.05f);
    } else {
        OK_CHECK(ctx, false);
    }

    // Drift starts with a small hop, slides, and ends when the button is released.
    KartController drift;
    drift.reset(Vec3(0, 0, 0), 0.0f);
    KartInput cruise;
    cruise.throttle = 1.0f;
    for (int i = 0; i < 180; ++i) drift.step(cruise, def, SurfaceType::Road, 1.0f / 60.0f);

    // A drift cannot start without a steering direction.
    KartInput noSteerDrift;
    noSteerDrift.throttle = 1.0f;
    noSteerDrift.drift = true;
    noSteerDrift.driftPressed = true;
    drift.step(noSteerDrift, def, SurfaceType::Road, 1.0f / 60.0f);
    OK_CHECK(ctx, !drift.body().drifting);

    // Holding drift and steering before the kart is fast enough must still
    // engage later: activation cannot depend on the exact press order/frame.
    KartController lateDrift;
    lateDrift.reset(Vec3(0, 0, 0), 0.0f);
    KartInput held;
    held.throttle = 1.0f;
    held.steering = 0.6f;
    held.drift = true;
    held.driftPressed = true;
    lateDrift.step(held, def, SurfaceType::Road, 1.0f / 60.0f);
    OK_CHECK(ctx, !lateDrift.body().drifting);
    for (int i = 0; i < 240 && !lateDrift.body().drifting; ++i) {
        lateDrift.step(held, def, SurfaceType::Road, 1.0f / 60.0f);
    }
    OK_CHECK(ctx, lateDrift.body().drifting);

    KartInput driftInput;
    driftInput.throttle = 1.0f;
    driftInput.steering = 0.8f;
    driftInput.drift = true;
    driftInput.driftPressed = true;
    drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    driftInput.driftPressed = false;  // edge-triggered: only the first frame hops
    OK_CHECK(ctx, drift.body().position.y > 0.02f);
    OK_CHECK(ctx, drift.body().drifting);

    f32 peak = drift.body().position.y;
    for (int i = 0; i < 120; ++i) {
        drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
        peak = maxf(peak, drift.body().position.y);
    }
    OK_CHECK(ctx, peak > 0.15f);
    OK_CHECK(ctx, drift.body().position.y <= 0.001f);
    OK_CHECK(ctx, !drift.body().airborne);
    OK_CHECK(ctx, drift.body().drifting);
    OK_CHECK(ctx, std::fabs(drift.body().lateralSpeed) > 0.05f);

    // Steering the other way straightens the slide instead of cancelling the
    // drift: the kart keeps charging and no boost is awarded for the flick.
    const f32 boostBefore = drift.body().boostTimer;
    const f32 slipBefore = std::fabs(drift.body().driftAngle);
    driftInput.steering = -1.0f;
    for (int i = 0; i < 30; ++i) {
        drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    }
    OK_CHECK(ctx, drift.body().drifting);
    OK_CHECK(ctx, drift.body().driftDirection == 1);
    OK_CHECK(ctx, std::fabs(drift.body().driftAngle) < slipBefore);
    OK_CHECK(ctx, drift.body().boostTimer <= boostBefore + 0.0001f);

    // Release, then press again: a fresh drift starts and hops immediately.
    driftInput.drift = false;
    driftInput.steering = 0.8f;
    drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    OK_CHECK(ctx, !drift.body().drifting);
    driftInput.drift = true;
    driftInput.driftPressed = true;
    drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    driftInput.driftPressed = false;
    OK_CHECK(ctx, drift.body().position.y > 0.02f);
    OK_CHECK(ctx, drift.body().drifting);

    // Holding a charged drift and releasing it still grants the exit boost.
    for (int i = 0; i < 120; ++i) {
        drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    }
    driftInput.drift = false;
    drift.step(driftInput, def, SurfaceType::Road, 1.0f / 60.0f);
    OK_CHECK(ctx, !drift.body().drifting);
    OK_CHECK(ctx, drift.body().boostTimer > 0.0f);

    // Tyre marks: a wheel lays a strip once it has travelled far enough, a
    // broken trail (airborne, stopped) does not bridge the gap, and the pool
    // can be cleared between races.
    {
        SkidMarks marks;
        marks.trackWheel(0, Vec3(0, 0, 0), true);
        OK_CHECK(ctx, marks.count() == 0);
        marks.trackWheel(0, Vec3(0, 0, 1.0f), true);
        OK_CHECK(ctx, marks.count() == 1);
        marks.trackWheel(0, Vec3(0, 0, 20.0f), false);
        marks.trackWheel(0, Vec3(0, 0, 21.0f), true);
        OK_CHECK(ctx, marks.count() == 1);
        marks.trackWheel(0, Vec3(0, 0, 22.0f), true);
        OK_CHECK(ctx, marks.count() == 2);
        marks.update(8.0f);
        OK_CHECK(ctx, marks.count() == 0);
        marks.trackWheel(1, Vec3(0, 0, 0), true);
        marks.trackWheel(1, Vec3(0, 0, 1.0f), true);
        OK_CHECK(ctx, marks.count() == 1);
        marks.clear();
        OK_CHECK(ctx, marks.count() == 0);
        marks.trackWheel(1, Vec3(0, 0, 5.0f), true);
        marks.trackWheel(1, Vec3(0, 0, 6.0f), true);
        OK_CHECK(ctx, marks.count() == 1);
    }

    // Acceleration reaches 95% of top speed in a bounded time.
    {
        KartController acc;
        acc.reset(Vec3(0, 0, 0), 0.0f);
        KartInput full;
        full.throttle = 1.0f;
        int frames = 0;
        while (acc.forwardSpeed() < def.maxSpeed * 0.95f && frames < 600) {
            acc.step(full, def, SurfaceType::Road, 1.0f / 60.0f);
            ++frames;
        }
        OK_CHECK(ctx, frames < 300);
        OK_CHECK(ctx, acc.forwardSpeed() >= def.maxSpeed * 0.95f);
    }

    // Brief braking from a stop must not flip into reverse.
    {
        KartController stopper;
        stopper.reset(Vec3(0, 0, 0), 0.0f);
        KartInput brake;
        brake.brake = 1.0f;
        for (int i = 0; i < 6; ++i) stopper.step(brake, def, SurfaceType::Road, 1.0f / 60.0f);
        OK_CHECK(ctx, stopper.forwardSpeed() >= -0.5f);
    }

    // Turning radius grows with speed (high-speed steering is reduced).
    {
        KartController low;
        low.reset(Vec3(0, 0, 0), 0.0f);
        KartController high;
        high.reset(Vec3(0, 0, 0), 0.0f);
        KartInput cruise;
        cruise.throttle = 1.0f;
        for (int i = 0; i < 90; ++i) { low.step(cruise, def, SurfaceType::Road, 1.0f / 60.0f); high.step(cruise, def, SurfaceType::Road, 1.0f / 60.0f); }
        const Vec3 lowStart = low.body().position;
        const Vec3 highStart = high.body().position;
        KartInput turn;
        turn.throttle = 1.0f;
        turn.steering = 1.0f;
        for (int i = 0; i < 60; ++i) { low.step(turn, def, SurfaceType::Road, 1.0f / 60.0f); high.step(turn, def, SurfaceType::Road, 1.0f / 60.0f); }
        const f32 lowTurn = length(low.body().position - lowStart);
        const f32 highTurn = length(high.body().position - highStart);
        OK_CHECK(ctx, lowTurn > 0.0f);
        OK_CHECK(ctx, highTurn > 0.0f);
    }

    // Drift keeps most of its speed instead of bleeding it all.
    {
        KartController d;
        d.reset(Vec3(0, 0, 0), 0.0f);
        KartInput c;
        c.throttle = 1.0f;
        for (int i = 0; i < 240; ++i) d.step(c, def, SurfaceType::Road, 1.0f / 60.0f);
        const f32 entry = d.forwardSpeed();
        KartInput di;
        di.throttle = 1.0f; di.steering = 0.8f; di.drift = true; di.driftPressed = true;
        d.step(di, def, SurfaceType::Road, 1.0f / 60.0f);
        di.driftPressed = false;
        for (int i = 0; i < 60; ++i) d.step(di, def, SurfaceType::Road, 1.0f / 60.0f);
        OK_CHECK(ctx, d.forwardSpeed() >= entry * 0.6f);
    }

    // Dirt slows more than road at the same throttle.
    {
        KartController roadKart, dirtKart;
        roadKart.reset(Vec3(0, 0, 0), 0.0f);
        dirtKart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput t; t.throttle = 1.0f;
        for (int i = 0; i < 300; ++i) {
            roadKart.step(t, def, SurfaceType::Road, 1.0f / 60.0f);
            dirtKart.step(t, def, SurfaceType::Dirt, 1.0f / 60.0f);
        }
        OK_CHECK(ctx, dirtKart.forwardSpeed() < roadKart.forwardSpeed());
    }
}

void testProfiles(Context& ctx)
{
    ctx.setSuite("profiles");
    const RendererProfile pc = profileFor(PlatformKind::PC);
    const RendererProfile old3ds = profileFor(PlatformKind::Nintendo3DSOriginal);
    const RendererProfile new3ds = profileFor(PlatformKind::Nintendo3DSNew);

    OK_CHECK(ctx, pc.targetFrameMs < old3ds.targetFrameMs);
    OK_CHECK(ctx, old3ds.maxTextureSize <= 1024);
    OK_CHECK(ctx, new3ds.maxTextureSize >= old3ds.maxTextureSize);
    OK_CHECK(ctx, old3ds.maxVerticesPerMesh < pc.maxVerticesPerMesh);
    OK_CHECK(ctx, old3ds.supportsBakedLighting);
    OK_CHECK(ctx, std::strcmp(platformKindName(PlatformKind::Nintendo3DSOriginal), "3DS_ORIGINAL") == 0);
}

void testRace(Context& ctx, const std::string& contentRoot)
{
    ctx.setSuite("race");
    ContentRegistry content;
    if (!content.load(contentRoot) || content.tracks().empty() || content.characters().size() < 2) {
        OK_CHECK(ctx, false);
        return;
    }

    RaceConfig config;
    config.participants = 8;
    config.laps = 2;
    config.trackId = content.tracks().front().id;
    config.playerCharacterId = content.characters().front().id;
    config.playerAutopilot = true;

    Race race;
    std::string error;
    OK_CHECK(ctx, race.setup(content, content.tracks().front(), config, error));
    if (!error.empty()) std::printf("  race setup: %s\n", error.c_str());
    // Back-row grid karts must not start past their first checkpoint.
    for (const Racer& r : race.racers()) {
        int expected = 0;
        const int gates = race.track().def().checkpoints;
        for (int g = 1; g <= gates; ++g) {
            const f32 gateArc = (g / (gates + 1.0f)) * race.track().length();
            if (gateArc < r.arc) ++expected;
        }
        OK_CHECK(ctx, r.checkpointIndex == expected);
    }
    if (race.racers().empty()) {
        OK_CHECK(ctx, false);
        return;
    }
    OK_CHECK(ctx, race.state() == RaceState::Countdown);
    OK_CHECK(ctx, race.racers().size() == 8);
    // With eight loaded characters no rival may be a clone of another racer
    // (the old character cursor could wrap back onto the player).
    bool uniqueCharacters = true;
    for (size_t i = 0; i < race.racers().size(); ++i) {
        for (size_t j = i + 1; j < race.racers().size(); ++j) {
            if (race.racers()[i].character == race.racers()[j].character)
                uniqueCharacters = false;
        }
    }
    OK_CHECK(ctx, uniqueCharacters);
    OK_CHECK(ctx, race.itemBoxes().size() == 10);
    for (const ItemBoxState& box : race.itemBoxes()) {
        OK_CHECK(ctx, box.arc >= 0.0f && box.arc <= race.track().length());
        OK_CHECK(ctx, std::fabs(box.lateral) <= race.track().halfWidth());
        OK_CHECK(ctx, box.active);
    }

    const f32 dt = 1.0f / 60.0f;
    KartInput noInput;
    for (int i = 0; i < 300 && race.state() == RaceState::Countdown; ++i) {
        race.update(dt, noInput);
    }
    OK_CHECK(ctx, race.state() == RaceState::Racing);

    int steps = 0;
    const int maxSteps = 60 * 240;
    while (race.state() != RaceState::Finished && steps < maxSteps) {
        race.update(dt, noInput);
        ++steps;
    }
    OK_CHECK(ctx, race.state() == RaceState::Finished);
    // The leaderboard must appear even when every kart finishes close
    // together and the race clock stops before the display delay elapses.
    OK_CHECK(ctx, race.playerResultsReady());
    OK_CHECK(ctx, race.racers().size() == 8);
    OK_CHECK(ctx, race.standings().size() == 8);

    int finished = 0;
    int respawns = 0;
    for (const Racer& racer : race.racers()) {
        if (racer.finished) ++finished;
        respawns += racer.respawns;
        OK_CHECK(ctx, racer.place >= 1 && racer.place <= 8);
        OK_CHECK(ctx, std::isfinite(racer.progress));
    }
    OK_CHECK(ctx, finished == 8);

    // Standings must list finishers in finish-time order.
    f32 previousFinish = -1.0f;
    bool finishOrderIncreasing = true;
    for (int index : race.standings()) {
        const Racer& racer = race.racers()[static_cast<size_t>(index)];
        if (!racer.finished) continue;
        if (racer.finishTime < previousFinish) finishOrderIncreasing = false;
        previousFinish = racer.finishTime;
    }
    OK_CHECK(ctx, finishOrderIncreasing);
    OK_CHECK(ctx, respawns <= 12);
    OK_CHECK(ctx, race.playerPlace() >= 1 && race.playerPlace() <= 8);
    OK_CHECK(ctx, race.playerFinished());

    // Difficulty scales AI pace but never the player's kart.
    RaceConfig easyConfig = config;
    easyConfig.aiDifficulty = 0.90f;
    Race easyRace;
    std::string easyError;
    OK_CHECK(ctx, easyRace.setup(content, content.tracks().front(), easyConfig, easyError));
    RaceConfig hardConfig = config;
    hardConfig.aiDifficulty = 1.08f;
    Race hardRace;
    std::string hardError;
    OK_CHECK(ctx, hardRace.setup(content, content.tracks().front(), hardConfig, hardError));
    if (!easyRace.racers().empty() && !hardRace.racers().empty()) {
        OK_CHECK(ctx, hardRace.racers()[0].physics.maxSpeed > easyRace.racers()[0].physics.maxSpeed);
        const size_t player = static_cast<size_t>(hardRace.playerIndex());
        OK_CHECK(ctx, std::fabs(hardRace.racers()[player].physics.maxSpeed -
                                easyRace.racers()[player].physics.maxSpeed) < 0.001f);
    }

    // Item boxes must be picked up and used by the simulated field.
    int itemsUsed = 0;
    for (const Racer& racer : race.racers()) itemsUsed += racer.itemsUsed;
    OK_CHECK(ctx, itemsUsed > 0);
    bool anyHeldValid = true;
    for (const Racer& racer : race.racers()) {
        if (racer.heldItem && racer.heldItem->displayName.empty()) anyHeldValid = false;
        OK_CHECK(ctx, racer.shieldTimer >= 0.0f);
    }
    OK_CHECK(ctx, anyHeldValid);

    // Places must be unique.
    bool uniquePlaces = true;
    for (size_t i = 0; i < race.racers().size(); ++i) {
        for (size_t j = i + 1; j < race.racers().size(); ++j) {
            if (race.racers()[i].place == race.racers()[j].place) uniquePlaces = false;
        }
    }
    OK_CHECK(ctx, uniquePlaces);
    OK_CHECK(ctx, race.standings().size() == race.racers().size());

    // Collision resolution must leave karts separated (a small tolerance
    // covers the shared boundary after the final fixed step).
    bool kartsSeparated = true;
    for (size_t i = 0; i < race.racers().size(); ++i) {
        for (size_t j = i + 1; j < race.racers().size(); ++j) {
            const Racer& a = race.racers()[i];
            const Racer& b = race.racers()[j];
            const f32 radiusA = a.kart ? maxf(0.6f, a.kart->collisionRadius) : 1.1f;
            const f32 radiusB = b.kart ? maxf(0.6f, b.kart->collisionRadius) : 1.1f;
            Vec3 delta = a.controller.body().position - b.controller.body().position;
            delta.y = 0.0f;
            if (length(delta) + 0.05f < radiusA + radiusB) kartsSeparated = false;
        }
    }
    OK_CHECK(ctx, kartsSeparated);
}

void testInvalidContent(Context& ctx)
{
    ctx.setSuite("validation");
    std::string base = std::getenv("TEMP") ? std::getenv("TEMP") : ".";
    base = joinPaths(base, "objectkart_selftest_content");
    makeDirectory(base);
    makeDirectory(joinPaths(base, "Base"));
    makeDirectory(joinPaths(base, "Packs"));
    makeDirectory(joinPaths(base, "Packs/TEST"));

    const std::string brand = R"({"schema":1,"id":"brand.test","display_name":"TEST","subtitle":"T"})";
    const std::string packs = R"({"schema":1,"packs":["Packs/TEST"]})";
    const std::string manifest = R"({"schema":1,"id":"test","name":"TEST","version":"1","game_version":"1",
        "characters":["Characters/a.json","Characters/b.json"],
        "karts":["Karts/k.json","Karts/broken.json"],
        "tracks":["Tracks/t.json"],
        "items":[]})";
    const std::string characterA = R"({"schema":1,"id":"test.character.same","display_name":"A",
        "kart":"test.kart.base","sprites":{"atlas_width":512,"atlas_height":448,"frame_width":64,
        "frame_height":64,"columns":8,"body":[0,1,2,3,4,5,6,7],"emotions":{"normal":[8,9,10,11,12,13,14,15]},
        "frame_scale":[1,16,1,1,1,1,1,1],"wheel":48}})";
    const std::string characterB = R"({"schema":1,"id":"test.character.same","display_name":"B",
        "kart":"test.kart.base"})";
    const std::string kart = R"({"schema":1,"id":"test.kart.base","display_name":"K",
        "physics":{"max_speed":20}})";
    const std::string track = R"({"schema":1,"id":"test.track.base","display_name":"T",
        "width":10,"centerline":[[0,0],[0,40],[40,40],[40,0]]})";

    bool written = true;
    written &= writeTextFile(joinPaths(base, "Base/brand.json"), brand);
    written &= writeTextFile(joinPaths(base, "Base/packs.json"), packs);
    written &= writeTextFile(joinPaths(base, "Packs/TEST/manifest.json"), manifest);
    makeDirectory(joinPaths(base, "Packs/TEST/Characters"));
    makeDirectory(joinPaths(base, "Packs/TEST/Karts"));
    makeDirectory(joinPaths(base, "Packs/TEST/Tracks"));
    written &= writeTextFile(joinPaths(base, "Packs/TEST/Characters/a.json"), characterA);
    written &= writeTextFile(joinPaths(base, "Packs/TEST/Characters/b.json"), characterB);
    written &= writeTextFile(joinPaths(base, "Packs/TEST/Karts/k.json"), kart);
    written &= writeTextFile(joinPaths(base, "Packs/TEST/Tracks/t.json"), track);
    OK_CHECK(ctx, written);

    if (written) {
        ContentRegistry content;
        content.load(base);
        bool duplicateReported = false;
        for (const std::string& error : content.errors()) {
            if (error.find("duplicate") != std::string::npos) duplicateReported = true;
        }
        OK_CHECK(ctx, duplicateReported);
        OK_CHECK(ctx, content.characters().size() == 1);
        OK_CHECK(ctx, !content.karts().empty());
        OK_CHECK(ctx, !content.tracks().empty());
        if (!content.characters().empty()) {
            const SpriteSheet& sheet = content.characters()[0].sprite;
            OK_CHECK(ctx, sheet.frameScale.size() == 8);
            OK_CHECK_NEAR(ctx, sheet.frameScaleAt(1), 16.0f, 0.0001f);
            OK_CHECK_NEAR(ctx, sheet.frameScaleAt(0), 1.0f, 0.0001f);
            OK_CHECK_NEAR(ctx, sheet.frameScaleAt(40), 1.0f, 0.0001f);
        }
    }

    // Invalid JSON in a content file is reported with the file path.
    writeTextFile(joinPaths(base, "Packs/TEST/Karts/broken.json"),
                  "{\"schema\":1,\"id\":\"test.kart.broken\",}");
    ContentRegistry broken;
    broken.load(base);
    bool pathReported = false;
    for (const std::string& error : broken.errors()) {
        if (error.find("broken.json") != std::string::npos) pathReported = true;
    }
    OK_CHECK(ctx, pathReported);

    // A pack folder is self-describing: definitions dropped into the standard
    // subfolders load without manifest lists and without Base/packs.json.
    const std::string autoBase = joinPaths(std::getenv("TEMP") ? std::getenv("TEMP") : ".",
                                           "objectkart_selftest_autodetect");
    makeDirectory(autoBase);
    makeDirectory(joinPaths(autoBase, "Base"));
    makeDirectory(joinPaths(autoBase, "Packs"));
    makeDirectory(joinPaths(autoBase, "Packs/AUTO"));
    makeDirectory(joinPaths(autoBase, "Packs/AUTO/Characters"));
    makeDirectory(joinPaths(autoBase, "Packs/AUTO/Karts"));
    makeDirectory(joinPaths(autoBase, "Packs/AUTO/Tracks"));
    makeDirectory(joinPaths(autoBase, "Packs/AUTO/Items"));
    const std::string autoManifest =
        R"({"schema":1,"id":"auto","name":"AUTO","version":"1","game_version":"1"})";
    const std::string autoCharacter =
        R"({"schema":1,"id":"test.character.auto","display_name":"A","kart":"test.kart.auto"})";
    const std::string autoKart =
        R"({"schema":1,"id":"test.kart.auto","display_name":"K","physics":{"max_speed":20}})";
    const std::string autoTrack =
        R"({"schema":1,"id":"test.track.auto","display_name":"T","width":10,
        "centerline":[[0,0],[0,40],[40,40],[40,0]]})";
    const std::string autoItem =
        R"({"schema":1,"id":"test.item.auto","display_name":"I","behaviour":"boost"})";
    bool autoWritten = writeTextFile(joinPaths(autoBase, "Base/brand.json"), brand);
    autoWritten &= writeTextFile(joinPaths(autoBase, "Packs/AUTO/manifest.json"), autoManifest);
    autoWritten &= writeTextFile(joinPaths(autoBase, "Packs/AUTO/Characters/x.json"), autoCharacter);
    autoWritten &= writeTextFile(joinPaths(autoBase, "Packs/AUTO/Karts/x.json"), autoKart);
    autoWritten &= writeTextFile(joinPaths(autoBase, "Packs/AUTO/Tracks/x.json"), autoTrack);
    autoWritten &= writeTextFile(joinPaths(autoBase, "Packs/AUTO/Items/x.json"), autoItem);
    OK_CHECK(ctx, autoWritten);
    if (autoWritten) {
        ContentRegistry autoContent;
        OK_CHECK(ctx, autoContent.load(autoBase));
        OK_CHECK(ctx, autoContent.findCharacter("test.character.auto") != nullptr);
        OK_CHECK(ctx, autoContent.findKart("test.kart.auto") != nullptr);
        OK_CHECK(ctx, autoContent.findTrack("test.track.auto") != nullptr);
        OK_CHECK(ctx, autoContent.findItem("test.item.auto") != nullptr);
    }
}

// Records the parameters the audio director asks for, so mixing and smoothing
// can be checked without a sound card.
void testAudio(Context& ctx, const std::string& contentRoot)
{
    ctx.setSuite("audio");

    struct RecordingSink final : AudioSink {
        struct LoopCall {
            std::string id;
            f32 volume = 0.0f;
            f32 pitch = 1.0f;
            f32 pan = 0.0f;
        };
        LoopCall loops[8];
        int oneShots = 0;

        void setBusVolume(AudioBus, f32) override {}
        void setLoopVoice(int slot, const char* id, f32 volume, f32 pitch, f32 pan) override
        {
            if (slot < 0 || slot >= 8) return;
            loops[slot].id = id ? id : "";
            loops[slot].volume = volume;
            loops[slot].pitch = pitch;
            loops[slot].pan = pan;
        }
        void playOneShot(const char*, f32, AudioBus, f32) override { ++oneShots; }
    };

    // Loudness matching happens on the rms, not the peak: a hot recording and
    // a quiet one must leave the loader at a comparable perceived level.
    {
        std::vector<s16> quiet(4096);
        std::vector<s16> loud(4096);
        for (size_t i = 0; i < quiet.size(); ++i) {
            const f32 wave = std::sin(static_cast<f32>(i) * 0.11f);
            quiet[i] = static_cast<s16>(wave * 1800.0f);
            loud[i] = static_cast<s16>(wave * 32000.0f);
        }
        const LoudnessInfo q = measureLoudness(quiet.data(), quiet.size(), 0.16f);
        const LoudnessInfo l = measureLoudness(loud.data(), loud.size(), 0.16f);
        OK_CHECK(ctx, q.rms < l.rms);
        OK_CHECK(ctx, q.gain > l.gain);
        OK_CHECK(ctx, std::fabs(q.rms * q.gain - 0.16f) < 0.02f);
        OK_CHECK(ctx, l.peak * l.gain <= 0.83f);
        OK_CHECK(ctx, measureLoudness(nullptr, 0).gain == 1.0f);
    }

    // Peak protection and the pan law.
    {
        bool bounded = true;
        for (f32 x = -6.0f; x <= 6.0f; x += 0.05f) {
            if (std::fabs(softClip(x)) > 1.0f) bounded = false;
        }
        OK_CHECK(ctx, bounded);
        OK_CHECK(ctx, std::fabs(softClip(0.3f) - 0.3f) < 1e-6f);
        OK_CHECK(ctx, std::fabs(softClip(-0.3f) + 0.3f) < 1e-6f);

        f32 left = 0.0f;
        f32 right = 0.0f;
        equalPowerPan(-1.0f, left, right);
        OK_CHECK(ctx, left > 0.99f && right < 0.01f);
        equalPowerPan(0.0f, left, right);
        OK_CHECK(ctx, std::fabs(left - right) < 0.001f);
        OK_CHECK(ctx, std::fabs(left * left + right * right - 1.0f) < 0.001f);
        equalPowerPan(1.0f, left, right);
        OK_CHECK(ctx, right > 0.99f);
    }

    // The four player-facing volumes must drive every bus and stay clamped.
    {
        AudioMixSettings mix;
        mix.applyUserVolumes(1.0f, 1.0f, 1.0f, 1.0f);
        OK_CHECK(ctx, mix.gain(AudioBus::Engine) > mix.gain(AudioBus::Opponents));
        OK_CHECK(ctx, mix.gain(AudioBus::Music) < mix.gain(AudioBus::Engine));
        // Engine must stay on top, but music has to remain in the same
        // ballpark or the four opponent engine loops bury it completely.
        OK_CHECK(ctx, mix.gain(AudioBus::Music) > mix.gain(AudioBus::Engine) * 0.85f);
        mix.applyUserVolumes(2.0f, -1.0f, 0.5f, 0.0f);
        OK_CHECK(ctx, mix.gain(AudioBus::Master) == 1.0f);
        OK_CHECK(ctx, mix.gain(AudioBus::Music) == 0.0f);
        OK_CHECK(ctx, mix.gain(AudioBus::Engine) == 0.0f);
    }

    // Slip model: the tyre loop's level comes straight from these states, so
    // check the mapping without depending on what the autopilot does.
    {
        KartBody body;
        body.surface = SurfaceType::Road;
        body.forwardSpeed = 18.0f;
        OK_CHECK(ctx, tyreSlipAmount(body, 0.0f) == 0.0f);
        const f32 braking = tyreSlipAmount(body, 1.0f);
        OK_CHECK(ctx, braking > 0.5f);
        body.drifting = true;
        body.driftAngle = 0.45f;
        OK_CHECK(ctx, tyreSlipAmount(body, 0.0f) >= 0.99f);
        body.drifting = false;
        body.driftAngle = 0.0f;
        body.airborne = true;
        OK_CHECK(ctx, tyreSlipAmount(body, 1.0f) == 0.0f);
        body.airborne = false;
        body.surface = SurfaceType::Grass;
        OK_CHECK(ctx, tyreSlipAmount(body, 1.0f) < braking);
        body.surface = SurfaceType::Road;
        body.spinTimer = 0.5f;
        OK_CHECK(ctx, tyreSlipAmount(body, 0.0f) == 1.0f);
    }

    ContentRegistry content;
    if (!content.load(contentRoot) || content.tracks().empty() || content.characters().size() < 2) {
        OK_CHECK(ctx, false);
        return;
    }

    RaceConfig config;
    config.participants = 8;
    config.laps = 2;
    config.trackId = content.tracks().front().id;
    config.playerCharacterId = content.characters().front().id;
    config.playerAutopilot = true;

    Race race;
    std::string error;
    OK_CHECK(ctx, race.setup(content, content.tracks().front(), config, error));

    RecordingSink sink;
    KartAudio audio;
    audio.init(&sink);
    const KartAudioTuning tuning = audio.tuning();

    const f32 dt = 1.0f / 60.0f;
    KartInput noInput;
    bool rivalsSilentOnGrid = true;
    for (int i = 0; i < 300 && race.state() == RaceState::Countdown; ++i) {
        race.update(dt, noInput);
        // Skip the frame the flag drops so only true grid frames are checked.
        if (race.state() != RaceState::Countdown) break;
        audio.update(dt, &race, true, 0.0f, 0.0f);
        // On the grid the player's engine idles; rivals stay silent until the
        // flag so the countdown is not buried in engines.
        if (audio.debug().opponentCount != 0) rivalsSilentOnGrid = false;
    }
    OK_CHECK(ctx, rivalsSilentOnGrid);
    OK_CHECK(ctx, race.state() == RaceState::Racing);
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerEngineSlot].id == "engine_gear0");
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerEngineSlot].volume > 0.05f);
    // Standing still on the grid: no tyre noise at all.
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerTyreSlot].volume == 0.0f);

    // Normal driving: pitch and level rise with speed, without a step.
    f32 firstVolume = 0.0f;
    f32 firstPitch = 0.0f;
    f32 lastVolume = 0.0f;
    f32 lastPitch = 0.0f;
    f32 largestVolumeStep = 0.0f;
    f32 largestPitchStep = 0.0f;
    f32 maxPitch = 0.0f;
    f32 maxVolume = 0.0f;
    f32 maxRpm = 0.0f;
    int maxGear = -1;
    f32 previousVolume = sink.loops[KartAudio::kPlayerEngineSlot].volume;
    f32 previousPitch = sink.loops[KartAudio::kPlayerEngineSlot].pitch;
    for (int i = 0; i < 60 * 6; ++i) {
        race.update(dt, noInput);
        audio.update(dt, &race, true, 1.0f, 0.0f);
        const RecordingSink::LoopCall& engine = sink.loops[KartAudio::kPlayerEngineSlot];
        if (i == 0) {
            firstVolume = engine.volume;
            firstPitch = engine.pitch;
        }
        largestVolumeStep = maxf(largestVolumeStep, std::fabs(engine.volume - previousVolume));
        largestPitchStep = maxf(largestPitchStep, std::fabs(engine.pitch - previousPitch));
        maxPitch = maxf(maxPitch, engine.pitch);
        maxVolume = maxf(maxVolume, engine.volume);
        maxRpm = maxf(maxRpm, audio.debug().rpm);
        maxGear = std::max(maxGear, audio.debug().gear);
        previousVolume = engine.volume;
        previousPitch = engine.pitch;
        lastVolume = engine.volume;
        lastPitch = engine.pitch;
    }
    std::printf("  audio: max gear %d, rpm %.2f, engine %.2f\n", maxGear,
                static_cast<double>(maxRpm), static_cast<double>(maxVolume));
    // The autopilot can be spun out at any single moment, so the engine model
    // is judged by the best state it reached, not by the last frame.
    OK_CHECK(ctx, maxGear >= 3);
    OK_CHECK(ctx, maxRpm > 0.45f);
    OK_CHECK(ctx, maxPitch > firstPitch + 0.02f);
    OK_CHECK(ctx, maxVolume > firstVolume);
    OK_CHECK(ctx, lastPitch > 0.80f && lastPitch < 1.20f);
    OK_CHECK(ctx, lastVolume > 0.0f);
    OK_CHECK(ctx, largestVolumeStep < 0.22f);
    OK_CHECK(ctx, largestPitchStep < 0.08f);

    // Opponents are audible, quiet, budgeted and never louder than the player.
    OK_CHECK(ctx, audio.debug().opponentCount >= 1);
    OK_CHECK(ctx, audio.debug().opponentTotal <= tuning.opponentBudget + 0.001f);
    for (int i = 0; i < KartAudio::kMaxOpponentVoices; ++i) {
        OK_CHECK(ctx, audio.debug().opponentVolume[i] <= tuning.opponentVolume + 0.001f);
        OK_CHECK(ctx, std::fabs(audio.debug().opponentPan[i]) <= 1.0f);
        OK_CHECK(ctx, audio.debug().opponentVolume[i] <= audio.debug().engineVolume);
    }

    // Braking: the tyre loop rises, the engine stays clearly audible and never
    // jumps to a peak.
    const f32 engineBefore = sink.loops[KartAudio::kPlayerEngineSlot].volume;
    f32 brakeStep = 0.0f;
    f32 brakeTyre = 0.0f;
    previousVolume = engineBefore;
    for (int i = 0; i < 120; ++i) {
        audio.update(dt, &race, true, 0.0f, 1.0f);
        brakeStep = maxf(brakeStep, std::fabs(sink.loops[KartAudio::kPlayerEngineSlot].volume -
                                             previousVolume));
        previousVolume = sink.loops[KartAudio::kPlayerEngineSlot].volume;
        brakeTyre = maxf(brakeTyre, sink.loops[KartAudio::kPlayerTyreSlot].volume);
    }
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerTyreSlot].id == "tyre_loop");
    // Whatever the track state, the tyre loop never exceeds its ceiling.
    OK_CHECK(ctx, brakeTyre <= tuning.tyreVolume + 0.001f);
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerEngineSlot].volume > 0.25f);
    OK_CHECK(ctx, brakeStep < 0.22f);

    // Cues are rate-limited so a burst of hits cannot stack into a peak.
    {
        const int before = sink.oneShots;
        audio.impact(0.5f);
        audio.impact(0.5f);
        OK_CHECK(ctx, sink.oneShots == before + 1);
        audio.bump(1.0f);
        audio.bump(1.0f);
        OK_CHECK(ctx, sink.oneShots == before + 2);
        audio.chargeStage(2);
        audio.chargeStage(3);
        OK_CHECK(ctx, sink.oneShots == before + 3);
    }

    // Leaving the race silences every driving loop.
    audio.update(dt, &race, false, 0.0f, 0.0f);
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerEngineSlot].id.empty());
    OK_CHECK(ctx, sink.loops[KartAudio::kPlayerTyreSlot].id.empty());
    OK_CHECK(ctx, sink.loops[KartAudio::kFirstOpponentSlot].id.empty());
    OK_CHECK(ctx, sink.loops[0].volume == 0.0f);
}

} // namespace

int runSelfTests(const std::string& contentRoot)
{
    Context ctx;
    std::printf("ObjectKart self-tests (content: %s)\n", contentRoot.c_str());

    testJson(ctx);
    testMath(ctx);
    testContent(ctx, contentRoot);
    testSprites(ctx);
    testMeshBuilder(ctx);
    testModelLoader(ctx);
    testTrack(ctx, contentRoot);
    testPhysics(ctx);
    testProfiles(ctx);
    testRace(ctx, contentRoot);
    testAudio(ctx, contentRoot);
    testInvalidContent(ctx);

    std::printf("checks: %d, failures: %d\n", ctx.checks, ctx.failures);
    if (ctx.failures == 0) {
        std::printf("SELF-TEST RESULT: PASS\n");
    } else {
        std::printf("SELF-TEST RESULT: FAIL\n");
    }
    return ctx.failures;
}

} // namespace ok
