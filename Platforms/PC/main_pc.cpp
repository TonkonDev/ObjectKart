#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_opengl.h>

#include "Content/ContentRegistry.h"
#include "Core/Types.h"
#include "Core/Log.h"
#include "Game/GameApp.h"
#include "Gameplay/Race.h"
#include "GLRenderer.h"
#include "SDLPlatform.h"
#include "Tests/TestRegistry.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace {

int validateContent(const std::string& contentRoot)
{
    ok::ContentRegistry content;
    const bool loaded = content.load(contentRoot);

    std::printf("content root: %s\n", contentRoot.c_str());
    std::printf("packs: %u\n", static_cast<unsigned>(content.packs().size()));
    std::printf("characters: %u\n", static_cast<unsigned>(content.characters().size()));
    std::printf("karts: %u\n", static_cast<unsigned>(content.karts().size()));
    std::printf("tracks: %u\n", static_cast<unsigned>(content.tracks().size()));
    std::printf("items: %u\n", static_cast<unsigned>(content.items().size()));

    for (const std::string& warning : content.warnings()) {
        std::printf("[warn] %s\n", warning.c_str());
    }
    for (const std::string& error : content.errors()) {
        std::printf("[error] %s\n", error.c_str());
    }

    if (!loaded) {
        std::printf("CONTENT VALIDATION: FAILED\n");
        return 2;
    }
    if (!content.errors().empty()) {
        std::printf("CONTENT VALIDATION: FAILED (%u errors)\n",
                    static_cast<unsigned>(content.errors().size()));
        return 2;
    }
    std::printf("CONTENT VALIDATION: OK\n");
    return 0;
}

int runHeadlessRace(const std::string& contentRoot, bool debug = false)
{
    ok::ContentRegistry content;
    if (!content.load(contentRoot) || content.tracks().empty() ||
        content.characters().empty() || content.karts().empty()) {
        std::printf("headless race: content unavailable\n");
        return 2;
    }

    const ok::TrackDef& track = content.tracks().front();
    ok::RaceConfig config;
    config.participants = std::min(8, static_cast<int>(content.characters().size()));
    config.laps = track.laps;
    config.trackId = track.id;
    config.playerCharacterId = content.characters().front().id;
    config.playerAutopilot = true;

    ok::Race race;
    std::string error;
    if (!race.setup(content, track, config, error)) {
        std::printf("headless race setup failed: %s\n", error.c_str());
        return 3;
    }

    ok::KartInput input;
    const ok::f32 dt = 1.0f / 60.0f;
    const int maxSteps = 60 * 400;
    int steps = 0;
    const size_t racerCount = race.racers().size();
    std::vector<ok::f32> pathLength(racerCount, 0.0f);
    std::vector<ok::f32> driftTime(racerCount, 0.0f);
    std::vector<ok::f32> offroadTime(racerCount, 0.0f);
    std::vector<ok::Vec3> lastPosition(racerCount);
    std::vector<ok::f32> arcDistance(racerCount, 0.0f);
    std::vector<ok::f32> lateralDistance(racerCount, 0.0f);
    std::vector<ok::f32> maxLateral(racerCount, 0.0f);
    std::vector<ok::f32> lastArc(racerCount, 0.0f);
    std::vector<int> lastLap(racerCount, 1);
    for (size_t i = 0; i < racerCount; ++i) {
        lastPosition[i] = race.racers()[i].controller.body().position;
        lastArc[i] = race.racers()[i].arc;
        lastLap[i] = race.racers()[i].lap;
    }
    while (race.state() != ok::RaceState::Finished && steps < maxSteps) {
        race.update(dt, input);
        if (debug) {
            for (size_t i = 0; i < racerCount; ++i) {
                const ok::Racer& racer = race.racers()[i];
                const ok::KartBody& body = racer.controller.body();
                const ok::Vec3 delta = body.position - lastPosition[i];
                pathLength[i] += ok::length(delta);
                lastPosition[i] = body.position;
                ok::f32 dArc = racer.arc - lastArc[i];
                const ok::f32 trackLength = race.track().length();
                if (dArc > trackLength * 0.5f) dArc -= trackLength;
                if (dArc < -trackLength * 0.5f) dArc += trackLength;
                arcDistance[i] += std::fabs(dArc);
                lastArc[i] = racer.arc;
                const ok::TrackQuery q = race.track().query(body.position);
                lateralDistance[i] += std::fabs(ok::dot(delta, q.right));
                maxLateral[i] = ok::maxf(maxLateral[i], std::fabs(q.lateral));
                if (debug && racer.lap != lastLap[i]) {
                    std::printf("  [lap] racer %u lap %d at t=%.2f arcDist=%.1f arc=%.1f\n",
                                static_cast<unsigned>(i), racer.lap,
                                static_cast<double>(race.raceTime()),
                                static_cast<double>(arcDistance[i]),
                                static_cast<double>(racer.arc));
                    lastLap[i] = racer.lap;
                }
                if (body.drifting) driftTime[i] += dt;

                if (body.surface != ok::SurfaceType::Road && body.surface != ok::SurfaceType::Curb &&
                    body.surface != ok::SurfaceType::BoostPad) {
                    offroadTime[i] += dt;
                }
            }
        }
        ++steps;
    }

    if (debug) {
        const ok::f32 trackLength = race.track().length();
        std::printf("track length %.1fm\n", static_cast<double>(trackLength));
        for (size_t i = 0; i < racerCount; ++i) {
            const ok::Racer& racer = race.racers()[i];
            std::printf("  racer %u path %.1fm (%.0f%% of ideal) arc %.1fm lat %.1fm maxlat %.1f "
                        "drift %.1fs offroad %.1fs\n",
                        static_cast<unsigned>(i), static_cast<double>(pathLength[i]),
                        static_cast<double>(100.0f * pathLength[i] /
                                            (trackLength * static_cast<ok::f32>(config.laps))),
                        static_cast<double>(arcDistance[i]), static_cast<double>(lateralDistance[i]),
                        static_cast<double>(maxLateral[i]), static_cast<double>(driftTime[i]),
                        static_cast<double>(offroadTime[i]));
            (void)racer;
        }
    }

    int itemsUsed = 0;
    for (const ok::Racer& racer : race.racers()) itemsUsed += racer.itemsUsed;
    std::printf("item boxes: %u, items used: %d\n",
                static_cast<unsigned>(race.itemBoxes().size()), itemsUsed);
    if (debug) {
        const auto& counts = race.itemUseCounts();
        std::printf("item use breakdown:\n");
        for (size_t i = 0; i < counts.size(); ++i) {
            const char* name = (i < content.items().size()) ? content.items()[i].displayName.c_str() : "?";
            std::printf("  %-16s : %d\n", name, counts[i]);
        }
    }

    std::printf("track: %s   laps: %d   simulated: %.1fs   steps: %d\n",
                track.displayName.c_str(), config.laps,
                static_cast<double>(race.raceTime()), steps);
    std::printf("%-4s %-10s %-10s %-8s %s\n", "POS", "RACER", "LAP", "TIME", "STATUS");
    for (size_t i = 0; i < race.standings().size(); ++i) {
        const ok::Racer& racer = race.racers()[race.standings()[i]];
        char timeBuffer[32];
        if (racer.finished) {
            std::snprintf(timeBuffer, sizeof(timeBuffer), "%.2f", static_cast<double>(racer.finishTime));
        } else {
            std::snprintf(timeBuffer, sizeof(timeBuffer), "-");
        }
        std::printf("%-4u %-10s %-10d %-8s %s (respawns %d, items %d)\n",
                    static_cast<unsigned>(i + 1),
                    racer.character ? racer.character->displayName.c_str() : "?",
                    std::min(racer.lap, config.laps), timeBuffer,
                    racer.finished ? "FINISHED" : "RUNNING", racer.respawns, racer.itemsUsed);
    }

    if (race.state() != ok::RaceState::Finished) {
        std::printf("HEADLESS RACE: TIMEOUT\n");
        return 4;
    }
    std::printf("HEADLESS RACE: OK (player place %d)\n", race.playerPlace());
    return 0;
}

// Scripted handling probe used to tune feel without a driver. It drives the
// same KartController the game uses and prints objective handling numbers.
int runHandlingReport()
{
    using namespace ok;
    const f32 dt = 1.0f / 60.0f;
    KartPhysicsDef def;
    KartPhysicsDef grip = def;
    grip.maxSpeed = 25.5f;
    grip.grip = 10.0f;
    grip.driftGripMultiplier = 0.34f;
    grip.driftLateralFriction = 1.5f;
    grip.driftSteerRate = 2.35f;
    grip.highSpeedSteer = 0.26f;

    auto cruise = [&](KartController& kart, f32 seconds) {
        KartInput input;
        input.throttle = 1.0f;
        for (int i = 0; i < static_cast<int>(seconds / dt); ++i) {
            kart.step(input, def, SurfaceType::Road, dt);
        }
    };

    std::printf("HANDLING REPORT (standard kart, %s)\n", surfaceName(SurfaceType::Road));

    // 1. Acceleration 0 -> 95% top speed.
    {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput input;
        input.throttle = 1.0f;
        f32 time = 0.0f;
        f32 distance = 0.0f;
        while (time < 12.0f && kart.forwardSpeed() < def.maxSpeed * 0.95f) {
            kart.step(input, def, SurfaceType::Road, dt);
            time += dt;
            distance += kart.body().forwardSpeed * dt;
        }
        std::printf("0-95%% top speed: %.2fs, %.1fm\n", static_cast<double>(time),
                    static_cast<double>(distance));
    }

    // 2. Braking from top speed (full throttle 6 s first).
    {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        cruise(kart, 6.0f);
        const f32 entry = kart.forwardSpeed();
        KartInput input;
        input.brake = 1.0f;
        f32 time = 0.0f;
        f32 distance = 0.0f;
        while (time < 6.0f && kart.forwardSpeed() > 0.05f) {
            kart.step(input, def, SurfaceType::Road, dt);
            time += dt;
            distance += kart.body().forwardSpeed * dt;
        }
        std::printf("brake %.1f m/s -> 0: %.2fs, %.1fm\n", static_cast<double>(entry),
                    static_cast<double>(time), static_cast<double>(distance));
    }

    // 3. Turn radius at three speeds (full lock, 1 s).
    for (f32 target : {12.0f, 20.0f, 27.0f}) {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput input;
        input.throttle = 1.0f;
        for (int i = 0; i < 60 * 8 && kart.forwardSpeed() < target; ++i) {
            kart.step(input, def, SurfaceType::Road, dt);
        }
        const f32 entry = kart.forwardSpeed();
        input.steering = 1.0f;
        f32 yawBefore = kart.body().yaw;
        for (int i = 0; i < 60; ++i) kart.step(input, def, SurfaceType::Road, dt);
        const f32 omega = std::fabs(wrapPi(kart.body().yaw - yawBefore));
        const f32 speedNow = std::fabs(kart.forwardSpeed());
        const f32 radius = omega > 1e-4f ? speedNow / omega : 1e9f;
        std::printf("full-lock %.0f m/s: speed %.1f, radius %.1fm, slip %.1f deg\n",
                    static_cast<double>(entry), static_cast<double>(speedNow),
                    static_cast<double>(radius),
                    static_cast<double>(rad2deg(std::atan2(std::fabs(kart.body().lateralSpeed),
                                                           maxf(1.0f, speedNow)))));
    }

    // 4. Drift: 2 s hold, then release.
    {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        cruise(kart, 5.0f);
        KartInput input;
        input.throttle = 1.0f;
        input.steering = 1.0f;
        input.drift = true;
        input.driftPressed = true;
        f32 peakSlip = 0.0f;
        f32 peakSpeed = 0.0f;
        f32 travelled = 0.0f;
        const Vec3 driftStart = kart.body().position;
        const f32 startHeading = std::atan2(kart.body().velocity.x, kart.body().velocity.z);
        for (int i = 0; i < 120; ++i) {
            kart.step(input, def, SurfaceType::Road, dt);
            input.driftPressed = false;
            peakSlip = maxf(peakSlip, std::fabs(rad2deg(kart.body().driftAngle)));
            peakSpeed = maxf(peakSpeed, std::fabs(kart.forwardSpeed()));
        }
        const f32 charge = kart.body().driftCharge;
        const int tier = kart.body().driftTier;
        const f32 driftSpeed = std::fabs(kart.forwardSpeed());
        const f32 endHeading = std::atan2(kart.body().velocity.x, kart.body().velocity.z);
        const Vec3 driftEnd = kart.body().position;
        travelled = std::sqrt((driftEnd.x - driftStart.x) * (driftEnd.x - driftStart.x) +
                              (driftEnd.z - driftStart.z) * (driftEnd.z - driftStart.z));
        const f32 turned = std::fabs(wrapPi(endHeading - startHeading));
        std::printf("drift path: %.1fm travelled, %.0f deg turned, radius %.1fm\n",
                    static_cast<double>(travelled), static_cast<double>(rad2deg(turned)),
                    static_cast<double>(turned > 1e-3f ? travelled / turned : 1e9f));
        input.drift = false;
        input.steering = 0.0f;
        f32 boostPeak = driftSpeed;
        for (int i = 0; i < 60; ++i) {
            kart.step(input, def, SurfaceType::Road, dt);
            boostPeak = maxf(boostPeak, std::fabs(kart.forwardSpeed()));
        }
        std::printf("drift 2s: slip %.1f deg, charge %.2f tier %d, speed %.1f (peak %.1f)\n",
                    static_cast<double>(peakSlip), static_cast<double>(charge), tier,
                    static_cast<double>(driftSpeed), static_cast<double>(peakSpeed));
        std::printf("drift release: boost tier %d, peak speed next 1s %.1f (kick %.1f)\n",
                    kart.body().boostTier, static_cast<double>(boostPeak),
                    static_cast<double>(boostPeak - driftSpeed));
    }

    // 5. Surfaces, reverse and steering feel per kart.
    for (SurfaceType surface : {SurfaceType::Road, SurfaceType::Dirt, SurfaceType::Grass,
                                SurfaceType::Ice}) {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput input;
        input.throttle = 1.0f;
        for (int i = 0; i < 60 * 10; ++i) kart.step(input, def, surface, dt);
        std::printf("top speed on %-5s: %.1f m/s (%.0f km/h)\n", surfaceName(surface),
                    static_cast<double>(kart.forwardSpeed()),
                    static_cast<double>(kart.speedKmh()));
    }
    {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput input;
        input.brake = 1.0f;
        f32 time = 0.0f;
        while (time < 5.0f && kart.forwardSpeed() > -def.reverseSpeed * 0.95f) {
            kart.step(input, def, SurfaceType::Road, dt);
            time += dt;
        }
        std::printf("reverse from stop: %.2fs to %.1f m/s\n", static_cast<double>(time),
                    static_cast<double>(kart.forwardSpeed()));
    }
    {
        KartController kart;
        kart.reset(Vec3(0, 0, 0), 0.0f);
        KartInput input;
        input.throttle = 1.0f;
        for (int i = 0; i < 60 * 6; ++i) kart.step(input, grip, SurfaceType::Road, dt);
        const f32 entry = std::fabs(kart.forwardSpeed());
        input.steering = 1.0f;
        const f32 yawBefore = kart.body().yaw;
        for (int i = 0; i < 60; ++i) kart.step(input, grip, SurfaceType::Road, dt);
        const f32 omega = std::fabs(wrapPi(kart.body().yaw - yawBefore));
        std::printf("grip kart %.1f m/s radius: %.1fm\n", static_cast<double>(entry),
                    static_cast<double>(omega > 1e-4f ? std::fabs(kart.forwardSpeed()) / omega
                                                      : 1e9f));
    }
    return 0;
}

// Runs the same race twice and compares results: a regression guard for the
// fixed-step simulation's determinism. Exits 0 on PASS.
int runDeterminismCheck(const std::string& contentRoot)
{
    auto runOnce = [&](std::vector<ok::f32>& finishTimes, int& itemsUsed, ok::f32& simTime) {
        ok::ContentRegistry content;
        if (!content.load(contentRoot) || content.tracks().empty()) return false;
        const ok::TrackDef& track = content.tracks().front();
        ok::RaceConfig config;
        config.participants = std::min(8, static_cast<int>(content.characters().size()));
        config.laps = track.laps;
        config.trackId = track.id;
        config.playerCharacterId = content.characters().front().id;
        config.playerAutopilot = true;
        ok::Race race;
        std::string error;
        if (!race.setup(content, track, config, error)) return false;
        ok::KartInput input;
        const ok::f32 dt = 1.0f / 60.0f;
        int steps = 0;
        while (race.state() != ok::RaceState::Finished && steps < 60 * 400) {
            race.update(dt, input);
            ++steps;
        }
        finishTimes.assign(race.racers().size(), 0.0f);
        for (size_t i = 0; i < race.racers().size(); ++i) finishTimes[i] = race.racers()[i].finishTime;
        itemsUsed = 0;
        for (const ok::Racer& r : race.racers()) itemsUsed += r.itemsUsed;
        simTime = race.raceTime();
        return true;
    };

    std::vector<ok::f32> a, b;
    int itemsA = 0, itemsB = 0;
    ok::f32 timeA = 0.0f, timeB = 0.0f;
    if (!runOnce(a, itemsA, timeA) || !runOnce(b, itemsB, timeB)) {
        std::printf("DETERMINISM CHECK: content unavailable\n");
        return 2;
    }
    bool okResult = (itemsA == itemsB) && (std::fabs(timeA - timeB) < 1e-4f);
    if (a.size() != b.size()) okResult = false;
    for (size_t i = 0; i < a.size() && okResult; ++i) {
        if (std::fabs(a[i] - b[i]) > 1e-3f) okResult = false;
    }
    std::printf("run1: sim=%.3fs items=%d  run2: sim=%.3fs items=%d\n",
                static_cast<double>(timeA), itemsA, static_cast<double>(timeB), itemsB);
    for (size_t i = 0; i < a.size(); ++i) {
        std::printf("  racer %u finish %.3f vs %.3f\n", static_cast<unsigned>(i),
                    static_cast<double>(a[i]), static_cast<double>(b[i]));
    }
    std::printf("DETERMINISM CHECK: %s\n", okResult ? "PASS" : "FAIL");
    return okResult ? 0 : 4;
}

// Lightweight performance/memory report: struct sizes, pool capacities and a
// timed headless race. Useful for the 3DS budget pass.
int runPerfReport(const std::string& contentRoot)
{
    std::printf("PERF REPORT\n");
    std::printf("sizeof KartBody: %u bytes\n", static_cast<unsigned>(sizeof(ok::KartBody)));
    std::printf("sizeof Racer: %u bytes\n", static_cast<unsigned>(sizeof(ok::Racer)));
    std::printf("particle pool capacity: %d\n", ok::ParticleSystem::capacity());
    std::printf("skid mark segments: %d  tracks: %d\n", 900, 24);

    ok::ContentRegistry content;
    if (!content.load(contentRoot) || content.tracks().empty()) {
        std::printf("content unavailable\n");
        return 2;
    }
    const ok::TrackDef& track = content.tracks().front();
    ok::RaceConfig config;
    config.participants = std::min(8, static_cast<int>(content.characters().size()));
    config.laps = track.laps;
    config.trackId = track.id;
    config.playerCharacterId = content.characters().front().id;
    config.playerAutopilot = true;
    ok::Race race;
    std::string error;
    if (!race.setup(content, track, config, error)) {
        std::printf("setup failed: %s\n", error.c_str());
        return 3;
    }
    const auto start = std::chrono::high_resolution_clock::now();
    ok::KartInput input;
    const ok::f32 dt = 1.0f / 60.0f;
    int steps = 0;
    while (race.state() != ok::RaceState::Finished && steps < 60 * 400) {
        race.update(dt, input);
        ++steps;
    }
    const auto end = std::chrono::high_resolution_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(end - start).count();
    std::printf("simulated %.1fs in %d steps, %.3f ms total, %.4f ms/step\n",
                static_cast<double>(race.raceTime()), steps, ms, ms / static_cast<double>(steps));
    std::printf("racers: %u  item boxes: %u\n",
                static_cast<unsigned>(race.racers().size()),
                static_cast<unsigned>(race.itemBoxes().size()));
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::string contentRoot = "Content";
    bool selfTest = false;
    bool validate = false;
    bool headless = false;
    bool raceDebug = false;
    bool smokeTest = false;
    bool handlingReport = false;
    bool determinismCheck = false;
    bool perfReport = false;
    std::string screenshotPath;
    std::string screenshotFrames;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--self-test") {
            selfTest = true;
        } else if (argument == "--validate-content") {
            validate = true;
        } else if (argument == "--headless-race") {
            headless = true;
        } else if (argument == "--handling-report") {
            handlingReport = true;
        } else if (argument == "--determinism-check") {
            determinismCheck = true;
        } else if (argument == "--perf-report") {
            perfReport = true;
        } else if (argument == "--race-debug") {
            raceDebug = true;
            headless = true;
        } else if (argument == "--smoke-test") {
            smokeTest = true;
        } else if (argument == "--screenshot") {
            screenshotPath = "screenshot.png";
            if (i + 1 < argc && argv[i + 1][0] != '-') screenshotPath = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') screenshotFrames = argv[++i];
        } else if (argument == "--content") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--content requires a path\n");
                return 1;
            }
            contentRoot = argv[++i];
        } else if (argument == "--help" || argument == "-h") {
            std::printf("ObjectKart\n");
            std::printf("  --self-test          run headless engine tests\n");
            std::printf("  --validate-content   validate all content definitions\n");
            std::printf("  --headless-race      simulate a full autopilot race\n");
        std::printf("  --handling-report    print measured handling numbers\n");
        std::printf("  --race-debug         headless race with per-kart path telemetry\n");
            std::printf("  --smoke-test         render 180 frames of a race, then exit\n");
            std::printf("  --screenshot [file] [frames]  render a race frame and save a PNG\n");
            std::printf("  --content <dir>      content root (default: Content)\n");
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s (try --help)\n", argument.c_str());
            return 1;
        }
    }

    if (selfTest) {
        return ok::runSelfTests(contentRoot) == 0 ? 0 : 1;
    }
    if (validate) {
        return validateContent(contentRoot);
    }
    if (headless) {
        return runHeadlessRace(contentRoot, raceDebug);
    }
    if (handlingReport) {
        return runHandlingReport();
    }
    if (determinismCheck) {
        return runDeterminismCheck(contentRoot);
    }
    if (perfReport) {
        return runPerfReport(contentRoot);
    }
    if (determinismCheck) {
        return runDeterminismCheck(contentRoot);
    }
    if (perfReport) {
        return runPerfReport(contentRoot);
    }

    SDL_SetMainReady();

    ok::SDLPlatform platform;
    ok::PlatformConfig config;
    config.title = "ObjectKart";
    config.width = 1280;
    config.height = 720;
    config.vsync = true;
    config.contentRoot = contentRoot;

    if (!platform.init(config)) {
        std::fprintf(stderr, "failed to initialize the platform layer\n");
        return 1;
    }

    ok::GLRenderer renderer;
    if (!renderer.init(platform.nativeWindow(), platform.windowWidth(), platform.windowHeight())) {
        platform.showError("Failed to initialize the OpenGL renderer.");
        platform.shutdown();
        return 1;
    }

    ok::GameApp game;
    if (!game.init(platform, renderer)) {
        platform.showError("Failed to initialize the game.");
        renderer.shutdown();
        platform.shutdown();
        return 1;
    }

    if (!screenshotPath.empty()) {
        if (!game.startRaceForTest()) {
            platform.showError("Screenshot mode could not start a race.");
            game.shutdown();
            renderer.shutdown();
            platform.shutdown();
            return 5;
        }
        int frames = 240;
        if (!screenshotFrames.empty()) frames = std::atoi(screenshotFrames.c_str());
        for (int i = 0; i < frames; ++i) {
            if (!platform.pumpEvents()) break;
            game.update(1.0f / 60.0f);
            game.render();
            platform.present();
        }
        game.render();
        game.debugDumpCamera();
        const int shotWidth = renderer.width();
        const int shotHeight = renderer.height();
        std::vector<unsigned char> pixels(static_cast<size_t>(shotWidth * shotHeight * 4));
        glReadPixels(0, 0, shotWidth, shotHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        std::vector<unsigned char> flipped(pixels.size());
        for (int y = 0; y < shotHeight; ++y) {
            const unsigned char* src = pixels.data() + static_cast<size_t>((shotHeight - 1 - y) * shotWidth * 4);
            std::memcpy(flipped.data() + static_cast<size_t>(y * shotWidth * 4), src,
                        static_cast<size_t>(shotWidth * 4));
        }
        if (stbi_write_png(screenshotPath.c_str(), shotWidth, shotHeight, 4, flipped.data(),
                           shotWidth * 4) == 0) {
            std::fprintf(stderr, "failed to write %s\n", screenshotPath.c_str());
        } else {
            std::printf("SCREENSHOT: %s (%dx%d, frames=%d)\n", screenshotPath.c_str(), shotWidth,
                        shotHeight, frames);
        }
        game.shutdown();
        renderer.shutdown();
        platform.shutdown();
        return 0;
    }

    if (smokeTest) {
        if (!game.startRaceForTest()) {
            platform.showError("Smoke test could not start a race.");
            game.shutdown();
            renderer.shutdown();
            platform.shutdown();
            return 5;
        }
        int frames = 0;
        for (; frames < 180; ++frames) {
            if (!platform.pumpEvents()) break;
            game.update(1.0f / 60.0f);
            game.render();
            platform.present();
        }
        std::printf("SMOKE TEST: frames=%d draws=%d triangles=%d objects=%d\n", frames,
                    renderer.stats().drawCalls, renderer.stats().triangles,
                    renderer.stats().visibleObjects);
        game.shutdown();
        renderer.shutdown();
        platform.shutdown();
        return frames > 0 ? 0 : 5;
    }

    ok::f64 previous = platform.timeSeconds();
    while (platform.pumpEvents()) {
        const ok::f64 now = platform.timeSeconds();
        ok::f64 delta = now - previous;
        previous = now;
        if (delta < 0.0) delta = 0.0;
        if (delta > 0.1) delta = 0.1;

        game.update(static_cast<ok::f32>(delta));
        game.render();
        platform.present();

        if (game.quitRequested()) break;
    }

    game.shutdown();
    renderer.shutdown();
    platform.shutdown();
    return 0;
}
