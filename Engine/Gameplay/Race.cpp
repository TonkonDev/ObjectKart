#include "Gameplay/Race.h"

#include "Core/Log.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ok {

namespace {
constexpr int kMaxRacers = 8;
// Start grid: two karts per row, staggered along the opening straight. Rows
// stay close together so a good launch buys position, not the whole race.
constexpr f32 kGridStartArc = 10.0f;
constexpr f32 kGridRowSpacing = 5.8f;
constexpr f32 kGridLaneOffset = 2.45f;
// Spawn slots must stay at least this far apart, even if the start straight
// bends enough that two rows would otherwise fold onto each other.
constexpr f32 kGridMinSeparation = 3.2f;
constexpr f32 kOffTrackSnapBeyondBarrierMeters = 3.0f;
// Position-aware item weighting: the leader is offered defence, the back of
// the field gets the tools to come back. That spread is the main reason an
// early lead cannot simply be driven away from.
f32 itemWeightFor(const ItemDef& item, int place, int fieldSize)
{
    switch (item.behaviour) {
    case ItemBehaviour::Shield:
        return place <= 1 ? 2.6f : (place <= 3 ? 1.5f : 0.7f);
    case ItemBehaviour::Boost:
        if (place <= 1) return 0.7f;
        if (place <= 3) return 1.0f;
        return place >= fieldSize - 1 ? 2.8f : 1.6f;
    case ItemBehaviour::Projectile:
        if (place <= 1) return 0.5f;
        if (place <= 3) return 0.9f;
        return place >= fieldSize - 1 ? 1.8f : 1.3f;
    }
    return 1.0f;
}

// Fixed simulation rate and collision multipliers (named for tuning).
constexpr f32 kSimulationStepSeconds = 1.0f / 60.0f;
constexpr f32 kRammingImpulseScale = 1.45f;
constexpr f32 kBoostRammingMultiplier = 1.20f;
constexpr f32 kDriftRammingMultiplier = 1.10f;
} // namespace

bool Race::setup(const ContentRegistry& content, const TrackDef& trackDef, const RaceConfig& config,
                 std::string& error)
{
    config_ = config;
    // Deterministic seed derived from the race configuration so identical setups
    // reproduce identical races (ghosts, regression checks, replays). The old
    // wall-clock seed made results non-reproducible and broke ghost comparisons.
    u32 seed = 0x9e3779b9u;
    for (char c : config_.trackId) seed = seed * 131u + static_cast<u32>(c);
    seed ^= static_cast<u32>(config_.participants) * 0x9e3779b9u;
    seed ^= static_cast<u32>(config_.aiDifficulty * 1000.0f + 0.5f);
    for (char c : config_.playerCharacterId) seed = seed * 131u + static_cast<u32>(c);
    seed |= 1u;
    gridRng_ = seed;
    racers_.clear();
    standings_.clear();
    itemBoxes_.clear();
    projectiles_.clear();
    events_.clear();
    events_.reserve(32);
    items_ = &content.items();
    itemUseCounts_.assign(items_->size(), 0);
    finishedCount_ = 0;
    playerFinished_ = false;
    playerFinishTime_ = 0.0f;
    raceTime_ = 0.0f;
    state_ = RaceState::Countdown;
    countdown_ = 3.6f;

    if (!track_.build(trackDef, error)) {
        error = "track '" + trackDef.id + "': " + error;
        return false;
    }

    int participants = config_.participants;
    participants = participants < 2 ? 2 : (participants > kMaxRacers ? kMaxRacers : participants);
    if (static_cast<int>(content.characters().size()) < 2) {
        error = "at least two character definitions are required";
        return false;
    }
    if (participants > static_cast<int>(content.characters().size())) {
        participants = static_cast<int>(content.characters().size());
        log::warn("race participants limited to the number of loaded characters");
    }
    config_.participants = participants;
    config_.laps = config_.laps < 1 ? 1 : config_.laps;

    const CharacterDef* playerCharacter = content.findCharacter(config_.playerCharacterId);
    if (!playerCharacter) {
        playerCharacter = &content.characters().front();
    }

    // Rivals come from a pool that excludes the player's character. With the
    // participant cap above this guarantees every rival is unique, so the
    // player is never cloned on track (the old skip-then-wrap loop could fall
    // back to the player's character when the cursor reached the end).
    std::vector<const CharacterDef*> rivalPool;
    rivalPool.reserve(content.characters().size());
    if (!config_.rivalCharacterIds.empty()) {
        for (const std::string& id : config_.rivalCharacterIds) {
            const CharacterDef* character = content.findCharacter(id);
            if (!character || character == playerCharacter) continue;
            if (std::find(rivalPool.begin(), rivalPool.end(), character) == rivalPool.end()) {
                rivalPool.push_back(character);
            }
        }
    }
    if (rivalPool.empty()) {
        for (const CharacterDef& character : content.characters()) {
            if (&character != playerCharacter) rivalPool.push_back(&character);
        }
    }
    if (rivalPool.empty()) rivalPool.push_back(playerCharacter);

    // Only the chosen rivals can fill the grid. Shrink the field instead of
    // cloning a rival when the roster is shorter than the requested count.
    const int maxParticipants = std::min(kMaxRacers, static_cast<int>(rivalPool.size()) + 1);
    if (participants > maxParticipants) {
        participants = maxParticipants;
        log::warn("race participants limited to the chosen rival roster");
    }
    config_.participants = participants;

    // The player is one racer among the field; the grid order itself is
    // shuffled in spawnGrid, so the starting row changes every race.
    playerIndex_ = participants - 1;
    racers_.resize(static_cast<size_t>(participants));

    size_t characterCursor = 0;
    for (int i = 0; i < participants; ++i) {
        Racer& racer = racers_[static_cast<size_t>(i)];
        racer = Racer();
        racer.isPlayer = (i == playerIndex_);

        const CharacterDef* character = nullptr;
        if (racer.isPlayer) {
            character = playerCharacter;
        } else {
            character = rivalPool[characterCursor % rivalPool.size()];
            ++characterCursor;
        }

        racer.character = character;
        racer.kart = content.findKart(character->kartId);
        if (!racer.kart) racer.kart = &content.karts().front();
        racer.physics = racer.kart->physics;

        if (!racer.isPlayer) {
            racer.aiSkill = character->aiSkill;
            racer.aiAggression = character->aiAggression;
            // Compress skill differences so the pack stays close and competitive.
            racer.physics.maxSpeed *= 1.0f - (1.0f - racer.aiSkill) * 0.42f;
            racer.physics.acceleration *= 1.0f - (1.0f - racer.aiSkill) * 0.30f;
            const f32 difficulty = clampf(config_.aiDifficulty, 0.75f, 1.25f);
            racer.physics.maxSpeed *= difficulty;
            racer.physics.acceleration *= difficulty;
            // Aggression drives passing, defending and item use, so a small
            // lift here makes the field attack more without extra top speed.
            racer.aiAggression = clampf(racer.aiAggression * difficulty * 1.06f, 0.70f, 1.45f);
            // Spread the field across the road so it does not drive as one train.
            racer.aiLane = (static_cast<f32>(i % 3) - 1.0f) * 1.6f;
            const f32 variety = static_cast<f32>((i * 37) % 11) / 10.0f;
            racer.aiNoisePhase = 0.37f * static_cast<f32>(i) + variety * 2.0f;
            racer.aiDriftBias = 0.90f + 0.20f * variety;
            // Keep corner-speed personalities close: a wide spread made one
            // racer brake for every gentle bend and trail the field.
            racer.aiCornerBias = 0.96f + 0.08f * (1.0f - variety);
            // Personality is more than speed: risk drives late passes and
            // boost-pad attacks, patience drives waiting behind a rival.
            racer.aiRisk = clampf((racer.aiAggression - 0.88f) * 0.9f + variety * 0.35f,
                                  0.05f, 1.0f);
            racer.aiPatience = clampf(1.10f - racer.aiAggression * 0.45f +
                                          (1.0f - variety) * 0.35f,
                                      0.15f, 1.0f);
            racer.aiDriftCooldown = 0.8f * variety;
        }
    }

    spawnGrid(content);
    spawnItemBoxes();
    updatePlaces();
    return true;
}

void Race::spawnGrid(const ContentRegistry& content)
{
    (void)content;
    const int count = static_cast<int>(racers_.size());

    // Mario Kart style grid: shuffle the field over the slots every race so
    // the player is not locked to one row, and give every kart its own slot.
    int slotOfRacer[kMaxRacers] = {};
    for (int i = 0; i < count; ++i) slotOfRacer[i] = i;
    for (int i = count - 1; i > 0; --i) {
        const int pick = static_cast<int>(nextGridRandom() % static_cast<u32>(i + 1));
        std::swap(slotOfRacer[i], slotOfRacer[pick]);
    }

    // Build the slot positions first so overlapping spawns are impossible: a
    // slot that lands too close to an earlier one is pushed down the straight.
    f32 slotArc[kMaxRacers] = {};
    Vec3 slotPosition[kMaxRacers];
    for (int slot = 0; slot < count; ++slot) {
        const f32 lateral = (slot % 2 == 0) ? -kGridLaneOffset : kGridLaneOffset;
        f32 arc = kGridStartArc + static_cast<f32>(slot / 2) * kGridRowSpacing;
        Vec3 position;
        for (int attempt = 0; attempt < kMaxRacers; ++attempt) {
            position = track_.pointAt(arc) + track_.rightAt(arc) * lateral;
            bool tooClose = false;
            for (int other = 0; other < slot; ++other) {
                if (lengthSq(position - slotPosition[other]) <
                    kGridMinSeparation * kGridMinSeparation) {
                    tooClose = true;
                    break;
                }
            }
            if (!tooClose) break;
            arc += kGridMinSeparation;
        }
        slotArc[slot] = arc;
        slotPosition[slot] = position;
    }

    for (int i = 0; i < count; ++i) {
        Racer& racer = racers_[static_cast<size_t>(i)];
        const int slot = slotOfRacer[i];
        const f32 arc = slotArc[slot];
        const Vec3 forward = track_.forwardAt(arc);
        const f32 yaw = std::atan2(forward.x, forward.z);

        racer.controller.reset(slotPosition[slot], yaw);
        racer.arc = arc;
        racer.prevArc = arc;
        racer.lap = 1;

        // Grid slots after the first checkpoint must start with that gate
        // already counted; otherwise the back row cannot complete checkpoint 1
        // on lap 1 and drives a whole extra lap before its first lap registers.
        const int checkpointCount =
            track_.def().checkpoints < 4 ? 4 : track_.def().checkpoints;
        racer.checkpointIndex = 0;
        for (int gate = 0; gate < checkpointCount; ++gate) {
            const f32 gateArc = (static_cast<f32>(gate + 1) /
                                 static_cast<f32>(checkpointCount + 1)) *
                                track_.length();
            if (gateArc < arc) ++racer.checkpointIndex;
        }
        racer.finished = false;
        racer.finishTime = 0.0f;
        racer.progress = arc;
        racer.stuckTimer = 0.0f;
        racer.respawns = 0;
        racer.aiPrevYaw = yaw;
        racer.aiSteer = 0.0f;
        racer.aiLaneSmooth = 0.0f;
    }
}

u32 Race::nextGridRandom()
{
    gridRng_ ^= gridRng_ << 13;
    gridRng_ ^= gridRng_ >> 17;
    gridRng_ ^= gridRng_ << 5;
    return gridRng_;
}

void Race::update(f32 frameDt, const KartInput& playerInput)
{
    if (frameDt <= 0.0f) return;
    events_.clear();

    if (state_ == RaceState::Countdown) {
        countdown_ -= frameDt;
        if (countdown_ <= 0.0f) {
            countdown_ = 0.0f;
            state_ = RaceState::Racing;
            raceTime_ = 0.0f;
            accumulator_ = 0.0f;
        }
        updatePlaces();
        return;
    }
    if (state_ == RaceState::Finished) return;

    // Gameplay always advances at a fixed 60 Hz regardless of render rate.
    const f32 step = kSimulationStepSeconds;
    accumulator_ += frameDt;
    int steps = 0;
    while (accumulator_ + 1e-5f >= step && steps < 6) {
        simulateStep(step, playerInput);
        accumulator_ -= step;
        ++steps;
    }
    if (steps == 6) accumulator_ = 0.0f;

    updatePlaces();

    // Keep simulating until every racer is home so results are based on real
    // progress. The UI may show the player's results earlier.
    if (allFinished()) state_ = RaceState::Finished;
}

void Race::simulateStep(f32 dt, const KartInput& playerInput)
{
    raceTime_ += dt;

    for (size_t i = 0; i < racers_.size(); ++i) {
        Racer& racer = racers_[i];
        KartInput input;
        if (racer.isPlayer && !config_.playerAutopilot) {
            input = playerInput;
        } else {
            input = aiInput(racer, dt);
        }
        if (racer.finished) {
            input.throttle = 0.0f;
            input.brake = 0.6f;
            input.steering = 0.0f;
            input.drift = false;
            input.driftPressed = false;
            input.useItem = false;
        }
        if (input.useItem && racer.heldItem) useItem(racer, static_cast<int>(i), input.useItemBackwards);
        updateRacer(racer, input, dt);
    }

    collideRacers();
    updateProjectiles(dt);
    updateItemBoxes(dt);
    for (Racer& racer : racers_) updateProgress(racer);
}

SurfaceType Race::surfaceFor(const TrackQuery& query) const
{
    const f32 length = track_.length();
    if (length > 0.0f) {
        // Explicit boost pads and material zones win over the default split.
        for (const BoostPadDef& pad : track_.def().boostPads) {
            f32 delta = query.arc - pad.arc;
            if (delta > length * 0.5f) delta -= length;
            if (delta < -length * 0.5f) delta += length;
            if (std::fabs(delta) <= pad.halfLength &&
                std::fabs(query.lateral - pad.lateral) <= pad.halfWidth) {
                return SurfaceType::BoostPad;
            }
        }
        for (const SurfaceZoneDef& zone : track_.def().surfaceZones) {
            const bool inArc = zone.arcStart <= zone.arcEnd
                                   ? (query.arc >= zone.arcStart && query.arc <= zone.arcEnd)
                                   : (query.arc >= zone.arcStart || query.arc <= zone.arcEnd);
            if (!inArc) continue;
            if (query.lateral < zone.lateralMin || query.lateral > zone.lateralMax) continue;
            return zone.surface;
        }
    }

    const f32 lateral = std::fabs(query.lateral);
    if (lateral <= track_.halfWidth()) return SurfaceType::Road;
    if (lateral <= track_.halfWidth() + 0.9f) return SurfaceType::Curb;
    return SurfaceType::Grass;
}

void Race::pushEvent(RaceEventKind kind, const Vec3& position, f32 magnitude, int racer)
{
    if (events_.size() >= 32) return;
    RaceEvent event;
    event.kind = kind;
    event.position = position;
    event.magnitude = magnitude;
    event.racer = racer;
    events_.push_back(event);
}

void Race::updateRacer(Racer& racer, const KartInput& input, f32 dt)
{
    const TrackQuery before = track_.query(racer.controller.body().position);
    const SurfaceType surface = surfaceFor(before);

    racer.controller.step(input, racer.physics, surface, dt);

    const int index = static_cast<int>(&racer - racers_.data());
    KartBody& body = racer.controller.body();
    const TrackQuery after = track_.query(body.position);
    const f32 wallSpeed = std::fabs(dot(body.velocity, after.right));
    const bool hitWall = racer.controller.resolveBarriers(
        after, track_.barrierHalfWidth(),
        racer.kart ? maxf(0.6f, racer.kart->collisionRadius) : 1.1f);
    if (hitWall && wallSpeed > 2.0f) {
        pushEvent(RaceEventKind::WallHit, body.position, wallSpeed, index);
    }
    racer.arc = track_.query(body.position).arc;

    // Off-track recovery: if a kart ends up well beyond the barriers (wedged
    // corner, spin-out, or a bad respawn), snap it back to the centreline at
    // its current arc instead of letting it wander in the scenery. Keeps the
    // AI and the player from getting permanently stuck off the track.
    if (std::fabs(after.lateral) > track_.barrierHalfWidth() + kOffTrackSnapBeyondBarrierMeters &&
        state_ == RaceState::Racing && !racer.finished) {
        const f32 arc = racer.arc;
        const Vec3 pos = track_.pointAt(arc);
        const Vec3 fwd = track_.forwardAt(arc);
        body.position = pos;
        body.velocity = fwd * std::fabs(body.forwardSpeed) * 0.4f;
        body.forwardSpeed *= 0.4f;
        body.lateralSpeed = 0.0f;
        body.yaw = std::atan2(fwd.x, fwd.z);
        racer.stuckTimer = 0.0f;
        racer.respawns += 0;
    }

    // Drift-exit mini-turbo and landing feedback.
    if (body.eventBoost) {
        pushEvent(RaceEventKind::Boost, body.position, body.boostTier > 0
                                                            ? static_cast<f32>(body.boostTier)
                                                            : 1.0f,
                  index);
        body.eventBoost = false;
    }
    if (body.eventLanding) {
        pushEvent(RaceEventKind::Landing, body.position, body.landingImpact, index);
        body.eventLanding = false;
    }

    // Boost pads: an immediate, obvious kick when crossing one.
    if (surface == SurfaceType::BoostPad && !racer.finished && state_ == RaceState::Racing &&
        body.boostTimer < 0.05f) {
        racer.controller.applyBoost(racer.physics, 2);
        body.eventBoost = false;
        pushEvent(RaceEventKind::Boost, body.position, 1.4f, index);
    }

    if (state_ == RaceState::Racing && !racer.finished) {
        // Only a driver who is actually trying to move can be stuck. A kart
        // left alone (AFK player, a phone put down, a menu still open) is slow
        // on purpose; respawning it every few seconds used to shove it a couple
        // of metres forward for free, which looked like an idle teleport.
        const bool driving = input.throttle > 0.02f || input.brake > 0.02f ||
                             std::fabs(input.steering) > 0.02f || input.drift ||
                             input.driftPressed || input.useItem;
        if (std::fabs(body.forwardSpeed) < 1.3f && driving) {
            racer.stuckTimer += dt;
        } else {
            racer.stuckTimer = 0.0f;
        }
        if (racer.stuckTimer > 3.5f) {
            respawn(index);
        }
    }
}

void Race::updateProgress(Racer& racer)
{
    const f32 length = track_.length();
    if (length <= 0.0f) return;

    const f32 arc = racer.arc;
    // Shortest signed distance along the spline this step. Wrapping the start
    // line gives a small, correctly signed value instead of a whole lap, so
    // reversing over the line cannot count as forward progress.
    f32 forwardDistance = arc - racer.prevArc;
    if (forwardDistance > length * 0.5f) forwardDistance -= length;
    else if (forwardDistance < -length * 0.5f) forwardDistance += length;

    const int checkpointCount = track_.def().checkpoints < 4 ? 4 : track_.def().checkpoints;

    // Gates only count while driving forwards. Reversing used to satisfy every
    // gate through the wrapped distance, which let a player back over the line
    // and re-cross it to collect free laps.
    if (forwardDistance > 0.0f) {
        // A respawn, a wall push or a spin can leave a kart a few metres past a
        // gate it never technically crossed. Without a little slack that one
        // moment blocks every later gate and silently costs a whole lap, so a
        // gate just behind the kart counts too.
        constexpr f32 kGateSlack = 45.0f;
        while (racer.checkpointIndex < checkpointCount) {
            const f32 checkpointArc =
                (static_cast<f32>(racer.checkpointIndex + 1) /
                 static_cast<f32>(checkpointCount + 1)) *
                length;
            f32 distanceToCheckpoint = checkpointArc - racer.prevArc;
            if (distanceToCheckpoint < 0.0f) distanceToCheckpoint += length;
            const f32 pastBy = arc > checkpointArc ? arc - checkpointArc
                                                   : arc + length - checkpointArc;
            if (forwardDistance + 0.05f >= distanceToCheckpoint ||
                (pastBy > 0.0f && pastBy <= kGateSlack)) {
                ++racer.checkpointIndex;
            } else {
                break;
            }
        }
    }

    // A lap only counts on a forward crossing of the start line, with every
    // gate of the lap already collected. The band check keeps a backwards
    // crossing (arc jumping from just after the line to just before it) out.
    const bool crossedForward = forwardDistance > 0.0f && racer.prevArc > length * 0.75f &&
                                arc < length * 0.25f;
    if (crossedForward && !racer.finished) {
        if (racer.checkpointIndex >= checkpointCount) {
            ++racer.lap;
            racer.checkpointIndex = 0;
            if (racer.lap > config_.laps) {
                finishRacer(racer);
            }
        }
    }

    racer.prevArc = arc;
    racer.progress = static_cast<f32>(racer.lap - 1) * length + arc;
    if (racer.finished) racer.progress = static_cast<f32>(config_.laps + 1) * length;
}

void Race::finishRacer(Racer& racer)
{
    if (racer.finished) return;
    racer.finished = true;
    racer.finishTime = raceTime_;
    racer.place = ++finishedCount_;
    if (racer.isPlayer) {
        playerFinished_ = true;
        playerFinishTime_ = raceTime_;
    }
}

void Race::updatePlaces()
{
    std::vector<int> order(racers_.size());
    for (size_t i = 0; i < racers_.size(); ++i) order[i] = static_cast<int>(i);

    std::sort(order.begin(), order.end(), [this](int a, int b) {
        const Racer& ra = racers_[static_cast<size_t>(a)];
        const Racer& rb = racers_[static_cast<size_t>(b)];
        if (ra.finished != rb.finished) return ra.finished;
        if (ra.finished && rb.finished) return ra.finishTime < rb.finishTime;
        // Account for laps explicitly: a racer one (or more) laps ahead must
        // rank ahead regardless of where on the track each kart currently sits.
        // Falling back to arc alone counted positions backwards across the
        // start/finish line.
        if (ra.lap != rb.lap) return ra.lap > rb.lap;
        return ra.progress > rb.progress;
    });

    int nextPlace = 1;
    for (int index : order) {
        Racer& racer = racers_[static_cast<size_t>(index)];
        if (!racer.finished) racer.place = nextPlace;
        ++nextPlace;
    }
    standings_ = order;
}

void Race::collideRacers()
{
    for (size_t i = 0; i < racers_.size(); ++i) {
        for (size_t j = i + 1; j < racers_.size(); ++j) {
            Racer& a = racers_[i];
            Racer& b = racers_[j];
            Vec3 delta = a.controller.body().position - b.controller.body().position;
            delta.y = 0.0f;
            f32 distance = length(delta);
            // Clamp bogus zero/negative content radii: a broken hitbox must
            // never let karts pass through each other.
            const f32 radiusA = a.kart ? maxf(0.6f, a.kart->collisionRadius) : 1.1f;
            const f32 radiusB = b.kart ? maxf(0.6f, b.kart->collisionRadius) : 1.1f;
            const f32 minDistance = radiusA + radiusB;
            if (distance >= minDistance) continue;

            if (distance < 0.0001f) {
                delta = Vec3(1.0f, 0.0f, 0.0f);
                distance = 0.0001f;
            }

            const Vec3 normal = delta * (1.0f / distance);
            const f32 massA = a.kart ? maxf(0.2f, a.kart->physics.mass) : 1.0f;
            const f32 massB = b.kart ? maxf(0.2f, b.kart->physics.mass) : 1.0f;
            const f32 shareA = massB / (massA + massB);
            const f32 shareB = massA / (massA + massB);

            const f32 push = minDistance - distance;
            a.controller.body().position += normal * (push * shareA);
            b.controller.body().position -= normal * (push * shareB);

            // Momentum-ish shove: bumping a kart actually moves it, and the
            // rammer loses some speed as well.
            const Vec3 relative = a.controller.body().velocity - b.controller.body().velocity;
            const f32 along = dot(relative, normal);
            if (along < 0.0f) {
                // Ramming is stronger than a scrape: contact is how karts
                // fight for the line. Drifting or boosting into a rival adds
                // weight, so a mini-turbo side-swipe is a real attack.
                f32 impulse = -along * kRammingImpulseScale;
                if (a.controller.body().boosting) impulse *= kBoostRammingMultiplier;
                if (b.controller.body().boosting) impulse *= kBoostRammingMultiplier;
                if (a.controller.body().drifting) impulse *= kDriftRammingMultiplier;
                if (b.controller.body().drifting) impulse *= kDriftRammingMultiplier;
                a.controller.body().velocity += normal * (impulse * shareA);
                b.controller.body().velocity -= normal * (impulse * shareB);

                const Vec3 forwardA(std::sin(a.controller.body().yaw), 0.0f,
                                    std::cos(a.controller.body().yaw));
                const Vec3 forwardB(std::sin(b.controller.body().yaw), 0.0f,
                                    std::cos(b.controller.body().yaw));
                // The victim is also shoved across its line, so trading paint
                // through a corner spoils the exit instead of just scrubbing
                // speed.
                const Vec3 side = normal - forwardA * dot(normal, forwardA);
                if (lengthSq(side) > 1e-4f) {
                    const Vec3 shove = normalize(side);
                    b.controller.body().velocity += shove * (impulse * 0.34f);
                    a.controller.body().velocity -= shove * (impulse * 0.10f);
                }

                auto refresh = [](KartBody& body) {
                    const Vec3 f(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
                    const Vec3 r(std::cos(body.yaw), 0.0f, -std::sin(body.yaw));
                    body.forwardSpeed = dot(body.velocity, f);
                    body.lateralSpeed = dot(body.velocity, r);
                };
                refresh(a.controller.body());
                refresh(b.controller.body());

                // A hit across the nose is a side-swipe, not a following bump.
                // Those spin the victim out (losing its drift and its line) but
                // grant brief invulnerability so contact cannot chain-lock it.
                auto spinOutVictim = [&](Racer& victim, const Vec3& victimForward) {
                    const f32 flank = 1.0f - std::fabs(dot(normal, victimForward));
                    KartBody& body = victim.controller.body();
                    if (flank < 0.55f || impulse < 3.2f) return false;
                    if (body.spinTimer > 0.0f || body.invulnTimer > 0.0f || body.airborne) {
                        return false;
                    }
                    const f32 turn = normal.x * victimForward.z - normal.z * victimForward.x;
                    body.spinDir = turn >= 0.0f ? 1 : -1;
                    body.spinTimer = clampf(0.20f + impulse * 0.030f, 0.20f, 0.55f);
                    body.invulnTimer = maxf(body.invulnTimer, 1.0f);
                    body.drifting = false;
                    body.driftCharge = 0.0f;
                    body.driftTier = 0;
                    body.driftDirection = 0;
                    body.driftAngle = 0.0f;
                    body.driftRecoveryTimer = 0.0f;
                    return true;
                };
                const bool spunB = spinOutVictim(b, forwardB);
                const bool spunA = !spunB && spinOutVictim(a, forwardA);

                if (impulse > 1.5f) {
                    pushEvent(RaceEventKind::KartBump,
                              (a.controller.body().position + b.controller.body().position) * 0.5f +
                                  Vec3(0.0f, 0.5f, 0.0f),
                              impulse, -1);
                }
                if (spunA || spunB) {
                    const Racer& victim = spunA ? a : b;
                    pushEvent(RaceEventKind::SpinOut, victim.controller.body().position,
                              impulse, spunA ? static_cast<int>(i) : static_cast<int>(j));
                }
            }
        }
    }

    // Second separation pass: a three-kart pile-up can push one pair back
    // into another after the first resolution. Positions only here (no extra
    // impulses/events), so contact stays physical without multiplying hits.
    for (size_t i = 0; i < racers_.size(); ++i) {
        for (size_t j = i + 1; j < racers_.size(); ++j) {
            Racer& a = racers_[i];
            Racer& b = racers_[j];
            const f32 radiusA = a.kart ? maxf(0.6f, a.kart->collisionRadius) : 1.1f;
            const f32 radiusB = b.kart ? maxf(0.6f, b.kart->collisionRadius) : 1.1f;
            const f32 minDistance = radiusA + radiusB;
            Vec3 delta = a.controller.body().position - b.controller.body().position;
            delta.y = 0.0f;
            f32 distance = length(delta);
            if (distance >= minDistance) continue;
            if (distance < 0.0001f) {
                delta = Vec3(1.0f, 0.0f, 0.0f);
                distance = 0.0001f;
            }
            const Vec3 normal = delta * (1.0f / distance);
            const f32 push = (minDistance - distance) * 0.5f;
            a.controller.body().position += normal * push;
            b.controller.body().position -= normal * push;
        }
    }
}

KartInput Race::aiInput(Racer& racer, f32 dt)
{
    KartInput input;
    const KartBody& body = racer.controller.body();
    const KartPhysicsDef& def = racer.physics;
    const f32 maxSpeed = maxf(8.0f, def.maxSpeed);
    const f32 speed = std::fabs(body.forwardSpeed);
    const f32 speedRatio = clampf(speed / maxSpeed, 0.0f, 1.0f);
    const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
    const Vec3 right(std::cos(body.yaw), 0.0f, -std::sin(body.yaw));
    const f32 trackLength = track_.length();
    const f32 laneLimit = track_.halfWidth() * 0.58f;
    const int racerIndex = static_cast<int>(&racer - racers_.data());

    // Shortest signed distance from one arc to another. Handles the wrap at
    // the start/finish line so an item box just over the line is not treated
    // as a whole lap away.
    auto aheadDelta = [trackLength](f32 from, f32 to) {
        f32 d = to - from;
        if (d > trackLength * 0.5f) d -= trackLength;
        if (d < -trackLength * 0.5f) d += trackLength;
        return d;
    };

    racer.aiDriftCooldown = maxf(0.0f, racer.aiDriftCooldown - dt);
    racer.aiNoisePhase += dt;
    if (racer.aiNoisePhase > 200.0f) racer.aiNoisePhase -= 200.0f;

    // Recovery is handled by the race-layer stuck timer/respawn. Reversing
    // here fought the throttle on normal slow corners and made the field
    // slower, so the AI keeps driving and only respawns when truly wedged.

    // ---- read the road ahead -------------------------------------------
    // One scan of the next ~70 m gives the corner that matters, how far away
    // it starts and how long it runs. Everything below is derived from it:
    // the apex target, the drift plan and the corner speed.
    const f32 scan = clampf(18.0f + speed * 1.8f, 18.0f, 72.0f);
    const f32 gripYaw = def.steerRate * (1.0f - def.highSpeedSteer * 0.5f);
    const f32 driftYaw = def.driftSteerRate * 0.68f;
    const f32 brakeDecel = maxf(5.0f, def.braking * 0.62f);

    f32 strongest = track_.signedCurvatureAt(racer.arc + 3.0f);
    f32 strongestAt = 3.0f;    // metres ahead where it peaks
    bool inCorner = std::fabs(strongest) > 0.020f;
    if (!inCorner) {
        // Find the first bend ahead, not the sharpest one anywhere in the
        // scan: the kart has to react to the corner it reaches next.
        for (f32 d = 3.0f; d <= scan; d += 2.0f) {
            const f32 c = track_.signedCurvatureAt(racer.arc + d);
            if (std::fabs(c) > 0.022f) {
                strongest = c;
                strongestAt = d;
                inCorner = true;
                break;
            }
        }
    }
    if (inCorner) {
        // Walk on to that corner's apex, stopping at the exit or at an S-bend
        // where the road starts turning the other way.
        for (f32 d = strongestAt + 2.0f; d <= scan; d += 2.0f) {
            const f32 c = track_.signedCurvatureAt(racer.arc + d);
            if (std::fabs(c) < 0.016f) break;
            if (signf(c) != signf(strongest)) break;
            if (std::fabs(c) > std::fabs(strongest)) {
                strongest = c;
                strongestAt = d;
            }
        }
    }
    f32 cornerLength = 0.0f;
    for (f32 d = strongestAt; d <= strongestAt + 42.0f; d += 2.0f) {
        if (std::fabs(track_.signedCurvatureAt(racer.arc + d)) < 0.020f) break;
        cornerLength += 2.0f;
    }
    const bool driftCorner = std::fabs(strongest) > 0.023f && cornerLength > 9.0f;
    const f32 cornerSign = signf(strongest);

    // ---- speed plan ----------------------------------------------------
    // A kart can hold a corner while yawRate * radius covers its speed. Use
    // the kart's own steering authority, with the drift bonus available on a
    // long bend, and brake early enough (v^2 = vc^2 + 2 a s) to arrive at
    // corner speed instead of scrubbing it off in the middle.
    f32 speedLimit = maxSpeed * (1.00f + 0.04f * racer.aiAggression);
    for (f32 d = 3.0f; d <= scan; d += 2.0f) {
        const f32 c = track_.signedCurvatureAt(racer.arc + d);
        const f32 radius = 1.0f / maxf(std::fabs(c), 0.004f);
        const f32 yaw = (driftCorner && d < 30.0f) ? driftYaw : gripYaw * 0.88f;
        const f32 cornerSpeed = clampf(yaw * radius * 0.94f, 7.0f, maxSpeed);
        const f32 allowed = std::sqrt(cornerSpeed * cornerSpeed +
                                      2.0f * brakeDecel * maxf(0.0f, d - 2.0f));
        speedLimit = minf(speedLimit, allowed);
    }

    // ---- catch-up: the race should be decided late, not on the grid -----
    // Gap is measured in metres of lap progress, so a kart that has just been
    // passed still gets a nudge to fight back. Trailing karts gain up to 15%
    // top speed, a runaway leader eases by up to 5%. Both are capped and
    // gentle: the pack closes up, nobody teleports.
    f32 leaderProgress = 0.0f;
    f32 fieldProgress = 0.0f;
    for (const Racer& other : racers_) {
        leaderProgress = maxf(leaderProgress, other.progress);
        fieldProgress += other.progress;
    }
    fieldProgress /= static_cast<f32>(racers_.size());
    const f32 gapToLeader = maxf(0.0f, leaderProgress - racer.progress);
    const f32 leadOverField = maxf(0.0f, racer.progress - fieldProgress);
    const f32 catchUp = clampf(gapToLeader / 600.0f, 0.0f, 0.15f);
    const f32 easing = clampf((leadOverField - 70.0f) / 700.0f, 0.0f, 0.05f);
    speedLimit *= 1.0f + catchUp - easing;

    // Adaptive: keep the race alive based on the player's situation. If the
    // player is far behind, ease the AI field so the race stays winnable; if
    // the player is running away, give the rivals a small push. Never scales
    // the player's own kart.
    if (!racer.isPlayer) {
        const Racer& playerRacer = racers_[static_cast<size_t>(playerIndex_)];
        const f32 playerGapToLeader = maxf(0.0f, leaderProgress - playerRacer.progress);
        const f32 playerEase = clampf(playerGapToLeader / 500.0f, 0.0f, 0.07f);
        const f32 playerLeadOverField = maxf(0.0f, playerRacer.progress - fieldProgress);
        const f32 playerPressure = clampf((playerLeadOverField - 60.0f) / 600.0f, 0.0f, 0.05f);
        speedLimit *= 1.0f - playerEase + playerPressure;
    }

    // Everyone still in the fight pushes on the final lap, which keeps the
    // result open until the last sector instead of the last grid slot.
    const bool finalLap = racer.lap >= config_.laps;
    if (finalLap) speedLimit *= 1.025f;

    // ---- racing line ---------------------------------------------------
    f32 lane = racer.aiLane;
    const f32 cornerStrength = clampf(std::fabs(strongest) / 0.055f, 0.0f, 1.0f);
    const f32 apexLane = cornerSign * track_.halfWidth() * 0.32f * cornerStrength;
    const f32 aim = 7.0f + speed * 0.45f;
    const f32 apexWeight = clampf(1.0f - std::fabs(strongestAt - aim) / 16.0f, 0.0f, 1.0f);
    lane = lerpf(lane, apexLane, apexWeight * 0.75f);

    // ---- surface zones: step off ice/dirt when the road allows it ------
    // The speed plan already slows for low grip, but a racer with room can do
    // better than crossing the patch at all. Zones that span the whole road
    // are left alone; there is nowhere to step.
    if (!track_.def().surfaceZones.empty()) {
        for (const SurfaceZoneDef& zone : track_.def().surfaceZones) {
            if (zone.surface != SurfaceType::Ice && zone.surface != SurfaceType::Dirt)
                continue;
            if (zone.lateralMax - zone.lateralMin > laneLimit * 2.0f) continue;
            f32 zoneStart = aheadDelta(racer.arc, zone.arcStart);
            f32 zoneEnd = aheadDelta(racer.arc, zone.arcEnd);
            if (zoneEnd < zoneStart) zoneEnd += trackLength;
            if (zoneEnd < 0.0f || zoneStart > scan) continue;
            if (lane <= zone.lateralMin || lane >= zone.lateralMax) continue;
            const f32 left = clampf(zone.lateralMin - 0.8f, -laneLimit, laneLimit);
            const f32 right = clampf(zone.lateralMax + 0.8f, -laneLimit, laneLimit);
            const f32 pick = std::fabs(left - lane) < std::fabs(right - lane) ? left : right;
            lane = lerpf(lane, pick, 0.45f);
        }
    }

    // ---- item boxes: detour only while empty ---------------------------
    bool itemBoxTarget = false;
    f32 itemBoxLane = 0.0f;
    f32 itemBoxDist = 1e9f;
    if (!racer.heldItem) {
        for (const ItemBoxState& box : itemBoxes_) {
            if (!box.active) continue;
            const f32 d = aheadDelta(racer.arc, box.arc);
            if (d < 1.0f || d > 34.0f) continue;
            const f32 target = clampf(box.lateral, -laneLimit, laneLimit);
            const f32 sideBias = (racerIndex % 2 == 0) ? 0.35f : -0.35f;
            const f32 score = d + std::fabs(target - racer.aiLane) *
                                      (1.15f - 0.35f * racer.aiRisk) + sideBias;
            if (score < itemBoxDist) {
                itemBoxDist = score;
                itemBoxLane = target;
                itemBoxTarget = true;
            }
        }
    }
    if (itemBoxTarget) {
        // Do not dive across a sharp corner for a box; the line matters more.
        const f32 w = clampf(1.0f - itemBoxDist / 38.0f, 0.0f, 1.0f) * 0.70f *
                      (1.0f - cornerStrength * 0.45f);
        lane = lerpf(lane, itemBoxLane, w);
    }

    // ---- boost pads: line up when the next section is straight ---------
    if (!itemBoxTarget && std::fabs(strongest) < 0.045f) {
        bool padTarget = false;
        f32 padLane = 0.0f;
        f32 padDist = 1e9f;
        for (const BoostPadDef& pad : track_.def().boostPads) {
            const f32 d = aheadDelta(racer.arc, pad.arc);
            if (d < 2.0f || d > 55.0f) continue;
            const f32 target = clampf(pad.lateral, -laneLimit, laneLimit);
            const f32 score = d + std::fabs(target - racer.aiLane) *
                                      (1.0f - 0.5f * racer.aiRisk);
            if (score < padDist) {
                padDist = score;
                padLane = target;
                padTarget = true;
            }
        }
        if (padTarget) {
            const f32 w = clampf(1.0f - padDist / 60.0f, 0.0f, 1.0f) *
                          (0.35f + 0.35f * racer.aiRisk);
            lane = lerpf(lane, padLane, w);
        }
    }

    // ---- nearby racers: overtake, follow, defend -----------------------
    // Count the traffic around the kart so the AI can decide whether a pass is
    // actually available instead of blindly swerving into a rival's side.
    f32 draftBonus = 1.0f;
    bool rivalAhead = false;
    f32 rivalAheadDist = 1e9f;
    f32 rivalAheadLat = 0.0f;
    f32 rivalAheadSpeed = 0.0f;
    bool rivalBehind = false;
    f32 rivalBehindDist = 1e9f;
    f32 rivalBehindLat = 0.0f;
    int nearbyTraffic = 0;
    for (const Racer& other : racers_) {
        if (&other == &racer) continue;
        const Vec3 delta = other.controller.body().position - body.position;
        const f32 distance = length(delta);
        if (distance < 0.001f || distance > 18.0f) continue;
        if (distance < 12.0f) ++nearbyTraffic;
        const f32 ahead = dot(delta, forward);
        const f32 lateral = dot(delta, right);
        if (ahead > 2.0f && std::fabs(lateral) < 3.4f) {
            if (distance < rivalAheadDist) {
                rivalAhead = true;
                rivalAheadDist = distance;
                rivalAheadLat = lateral;
                rivalAheadSpeed = std::fabs(other.controller.body().forwardSpeed);
            }
        } else if (ahead < -2.0f && std::fabs(lateral) < 3.0f) {
            if (distance < rivalBehindDist) {
                rivalBehind = true;
                rivalBehindDist = distance;
                rivalBehindLat = lateral;
            }
        }

        // At the start (or while boxed in) tucking into a slipstream just
        // piles karts onto each other; only draft once the field has sorted.
        const bool canDraft = raceTime_ > 2.5f && speed > 9.0f;
        if (canDraft && ahead > 4.0f && std::fabs(lateral) < 2.2f && distance > 5.5f) {
            // Directly behind: tuck into the slipstream before pulling out.
            lane = lerpf(lane, lateral * 0.6f, 0.5f);
            draftBonus = maxf(draftBonus, 1.03f);
        } else if (ahead > 0.0f && std::fabs(lateral) < 2.4f && distance < 5.0f) {
            // Too close to pass cleanly: do not rear-end the rival. Aggressive
            // racers accept a light bump instead of braking out of the tow.
            const f32 followGap = racer.aiAggression > 1.05f ? 0.995f : 0.94f;
            speedLimit = minf(speedLimit, rivalAheadSpeed * followGap);
        }
    }
    speedLimit *= draftBonus;

    // Start phase / heavy traffic: hold the line, keep a gap, no side-swiping.
    const bool startPhase = raceTime_ < 3.0f || speed < 9.0f;
    const bool heavyTraffic = nearbyTraffic >= 3;

    if (rivalAhead) {
        const f32 urgency = clampf(1.0f - rivalAheadDist / 18.0f, 0.0f, 1.0f);
        // Check whether the target passing lane is actually clear before
        // committing to a side move. A kart already sitting there means we
        // follow instead of pushing.
        bool targetLaneClear = true;
        if (rivalAheadDist < 14.0f) {
            f32 side = rivalAheadLat >= 0.0f ? -1.0f : 1.0f;
            if (std::fabs(rivalAheadLat) < 0.35f) {
                const f32 roomRight = laneLimit - racer.aiLane;
                const f32 roomLeft = laneLimit + racer.aiLane;
                side = (roomRight > roomLeft) ? 1.0f : -1.0f;
                if (racer.aiRisk > 0.70f) side = -side;
            }
            const f32 targetLane = racer.aiLane + side * (2.0f + 1.1f * racer.aiRisk) * urgency;
            for (const Racer& other : racers_) {
                if (&other == &racer) continue;
                const Vec3 od = other.controller.body().position - body.position;
                const f32 oa = dot(od, forward);
                if (oa < 1.0f || oa > rivalAheadDist + 4.0f) continue;
                const f32 ol = dot(od, right);
                if (std::fabs(ol - targetLane) < 2.6f) { targetLaneClear = false; break; }
            }
        }
        const bool safeToPass = !startPhase && !heavyTraffic &&
                                (std::fabs(strongest) < 0.040f || strongestAt > 18.0f ||
                                 rivalAheadDist > 7.0f) && targetLaneClear;
        // Patience controls how long a racer sits behind before committing.
        const bool wantsPass = !startPhase && racer.aiRisk > 0.15f && rivalAheadDist < 18.0f &&
                               (urgency > racer.aiPatience * 0.35f || racer.aiRisk > 0.55f ||
                                finalLap);
        if (safeToPass && wantsPass && speed > rivalAheadSpeed * 0.86f) {
            f32 side = rivalAheadLat >= 0.0f ? -1.0f : 1.0f;
            if (std::fabs(rivalAheadLat) < 0.35f) {
                // Pick the side with more room; risk-takers take the tighter one.
                const f32 roomRight = laneLimit - racer.aiLane;
                const f32 roomLeft = laneLimit + racer.aiLane;
                side = (roomRight > roomLeft) ? 1.0f : -1.0f;
                if (racer.aiRisk > 0.70f) side = -side;
            }
            lane += side * (2.0f + 1.1f * racer.aiRisk) * urgency;
            speedLimit = maxf(speedLimit, rivalAheadSpeed * 1.05f);
        } else {
            // Follow instead of ramming: keep a gap proportional to traffic.
            if (rivalAheadDist < 8.0f) {
                const f32 followGap = racer.aiAggression > 1.05f ? 0.99f : 0.92f;
                const f32 gapScale = heavyTraffic ? 0.88f : 1.0f;
                speedLimit = minf(speedLimit, rivalAheadSpeed * followGap * gapScale);
            }
        }
    }

    if (rivalBehind && rivalBehindDist < 9.0f && racer.aiAggression > 1.02f) {
        // Defend the line without swerving across the road: drift a little
        // toward the challenger's side, then get back on the racing line.
        const f32 urgency = clampf(1.0f - rivalBehindDist / 9.0f, 0.0f, 1.0f);
        lane = lerpf(lane, rivalBehindLat * 0.55f, 0.25f * urgency);
    }

    // Bolts ahead: move off their line. A bolt travels straight, so the
    // cheapest escape is lateral, not braking.
    for (const ProjectileState& projectile : projectiles_) {
        const Vec3 delta = projectile.position - body.position;
        const f32 distance = length(delta);
        if (distance < 0.001f || distance > 22.0f) continue;
        const Vec3 direction = delta * (1.0f / distance);
        if (dot(direction, forward) < 0.35f) continue;
        const f32 lateral = dot(delta, right);
        const f32 urgency = 1.0f - distance / 22.0f;
        lane += (lateral > 0.0f ? -1.0f : 1.0f) * 3.0f * urgency;
    }

    // Off the road: aim for the centre line so the kart recovers instead of
    // chasing an apex through the grass.
    if (body.surface != SurfaceType::Road) {
        lane = 0.0f;
    }

    lane = clampf(lane, -laneLimit, laneLimit);
    // Smooth lane changes: jerky avoidance targets make karts slalom.
    racer.aiLaneSmooth = lerpf(racer.aiLaneSmooth, lane, clampf(dt * 3.5f, 0.0f, 1.0f));
    lane = racer.aiLaneSmooth;

    // ---- surface plan: ice, dirt and grass lower the safe speed ---------
    // Probe the actual intended line, not only the centreline, so a dirt or
    // ice patch cut into one side of the road is seen before the kart hits it.
    auto surfaceScale = [](SurfaceType surface) {
        switch (surface) {
        case SurfaceType::Ice: return 0.74f;
        case SurfaceType::Dirt: return 0.84f;
        case SurfaceType::Grass: return 0.55f;
        case SurfaceType::Curb: return 0.96f;
        default: return 1.0f;
        }
    };
    f32 surfaceLimit = surfaceScale(body.surface);
    if (!track_.def().surfaceZones.empty()) {
        for (f32 d = 4.0f; d <= scan; d += 6.0f) {
            const f32 a = racer.arc + d;
            const Vec3 probe = track_.pointAt(a) + track_.rightAt(a) * lane;
            surfaceLimit = minf(surfaceLimit, surfaceScale(surfaceFor(track_.query(probe))));
        }
    }
    speedLimit *= surfaceLimit;

    // ---- steering ------------------------------------------------------
    // Tight corners need a shorter aim point: a long lookahead cuts the apex
    // and drives the kart into the inside wall of a hairpin.
    const f32 lookahead = (6.0f + speed * 0.5f) * (1.0f - 0.42f * cornerStrength);
    const f32 targetArc = racer.arc + lookahead;
    const Vec3 target = track_.pointAt(targetArc) + track_.rightAt(targetArc) * lane;
    const Vec3 toTarget = target - body.position;
    const Vec3 aimDirection =
        lengthSq(toTarget) > 1e-4f ? normalize(toTarget) : track_.forwardAt(targetArc);
    // Blend toward the tangent at speed: chasing a point makes the kart
    // correct its heading every frame, which reads as weaving.
    const f32 tangentBlend = clampf(speed / 55.0f, 0.0f, 0.45f);
    const Vec3 desiredDirection =
        normalize(lerp(aimDirection, track_.forwardAt(targetArc), tangentBlend));
    const f32 desiredYaw = std::atan2(desiredDirection.x, desiredDirection.z);
    f32 error = wrapPi(desiredYaw - body.yaw);
    if (std::fabs(error) < 0.012f) error = 0.0f;

    const f32 yawRate = dt > 1e-4f ? wrapPi(body.yaw - racer.aiPrevYaw) / dt : 0.0f;
    racer.aiPrevYaw = body.yaw;
    // Less gain at speed: a high-speed kart needs a smaller correction for the
    // same heading error, and over-correcting is what used to cause weaving.
    const f32 steeringGain = 1.6f + 1.2f * (1.0f - speedRatio);
    f32 steerCommand = error * steeringGain * racer.aiAggression - yawRate * 0.32f;

    // Personality error: imperfect inputs scale with skill and difficulty, so
    // Easy is beatable and Hard looks precise. It is deterministic, so races
    // replay identically.
    const f32 difficulty = clampf(config_.aiDifficulty, 0.75f, 1.25f);
    const f32 mistake =
        maxf(0.0f, (1.02f - racer.aiSkill) * 1.15f + (1.0f - difficulty) * 0.55f);
    const f32 wobble = std::sin(racer.aiNoisePhase * 1.9f + racer.aiNoisePhase * 0.37f);
    steerCommand += wobble * mistake * 0.6f;
    // Humans never hold a mathematically perfect line. A slow, deterministic
    // wander keeps the field from looking like it is on rails without making a
    // skilled racer miss the apex.
    const f32 wander = std::sin(racer.aiNoisePhase * 0.61f + racer.aiNoisePhase * 0.17f);
    steerCommand += wander * 0.035f * (1.0f - racer.aiSkill * 0.5f);

    const f32 steerTarget = clampf(steerCommand, -1.0f, 1.0f);
    racer.aiSteer = lerpf(racer.aiSteer, steerTarget, clampf(dt * 10.0f, 0.0f, 1.0f));
    input.steering = racer.aiSteer;

    // ---- throttle / brake ----------------------------------------------
    // Braking is proportional to how far over the limit the kart is, so it
    // trails off on corner exit instead of switching on and off.
    const f32 over = speed - speedLimit;
    if (over > 0.4f) {
        input.brake = clampf(over / maxf(3.0f, speedLimit * 0.5f), 0.15f, 0.9f);
        input.throttle = 0.0f;
    } else if (over > -0.2f) {
        input.throttle = 0.55f;
    } else {
        input.throttle = 1.0f;
        // Occasional lift on a straight: reads as a human easing off, and it
        // also keeps slipstream battles from being a pure throttle contest.
        const f32 liftWave = std::sin(racer.aiNoisePhase * 0.83f + 1.7f);
        if (liftWave > 0.988f && std::fabs(strongest) < 0.012f) input.throttle *= 0.72f;
    }

    // ---- drift plan ----------------------------------------------------
    // Drift every long bend, hold it through the apex, release on exit with
    // the mini-turbo. Short kinks are taken gripping rather than hopping.
    const bool inDrift = body.drifting;
    if (inDrift) {
        racer.aiDriftHold += dt;
        const bool turningThisWay =
            std::fabs(strongest) > 0.020f && cornerSign == static_cast<f32>(body.driftDirection);
        // Release once the nose has been turned past the line: holding a drift
        // into the exit is what used to run karts onto the grass.
        const bool overcooked = error * static_cast<f32>(body.driftDirection) < -0.05f;
        const bool cornerOver = !turningThisWay || overcooked || strongestAt > 30.0f ||
                                speed < 7.0f || racer.aiDriftHold > 1.5f;
        if (cornerOver) {
            input.drift = false;  // release fires the charged boost
            racer.aiDriftCooldown = 0.8f + (1.2f - racer.aiDriftBias) * 0.8f;
            racer.aiDriftHold = 0.0f;
        } else {
            input.drift = true;
            input.throttle = 1.0f;
            // Keep the nose pointed through the bend: steer into the drift,
            // harder when that also reduces the heading error. Never
            // counter-steer, or the AI straightens out its own boost.
            const f32 align =
                clampf(error * static_cast<f32>(body.driftDirection), -1.0f, 1.0f);
            input.steering = static_cast<f32>(body.driftDirection) *
                             clampf(0.85f + 0.25f * align, 0.25f, 1.0f);
        }
    } else {
        racer.aiDriftHold = 0.0f;
        const bool cornerSoon = driftCorner && strongestAt < 20.0f;
        const bool turningThisWay = signf(error) == cornerSign && std::fabs(error) > 0.03f;
        if (cornerSoon && turningThisWay && speed > 10.0f && racer.aiDriftCooldown <= 0.0f) {
            input.drift = true;
            input.driftPressed = true;
            input.steering = cornerSign * clampf(0.75f + 0.25f * cornerStrength, 0.0f, 1.0f);
        }
    }

    if (racer.heldItem) {
        bool backwards = false;
        if (aiWantsItem(racer, backwards)) {
            input.useItem = true;
            input.useItemBackwards = backwards;
        }
    }

    return input;
}

void Race::spawnItemBoxes()
{
    itemBoxes_.clear();
    if (!items_ || items_->empty()) return;
    const f32 length = track_.length();
    if (length <= 0.0f) return;
    const int count = 10;
    for (int i = 0; i < count; ++i) {
        ItemBoxState box;
        box.arc = length * ((static_cast<f32>(i) + 0.5f) / static_cast<f32>(count));
        box.lateral = (i % 2 == 0) ? -2.6f : 2.6f;
        itemBoxes_.push_back(box);
    }
}

void Race::updateItemBoxes(f32 dt)
{
    for (ItemBoxState& box : itemBoxes_) {
        if (!box.active) {
            box.respawnTimer = maxf(0.0f, box.respawnTimer - dt);
            if (box.respawnTimer <= 0.0f) box.active = true;
        }
    }
    if (!items_ || items_->empty()) return;

    for (Racer& racer : racers_) {
        if (racer.heldItem || racer.finished) continue;
        const Vec3& position = racer.controller.body().position;
        for (ItemBoxState& box : itemBoxes_) {
            if (!box.active) continue;
            const Vec3 center = track_.pointAt(box.arc) + track_.rightAt(box.arc) * box.lateral;
            const f32 dx = position.x - center.x;
            const f32 dz = position.z - center.z;
            if (dx * dx + dz * dz > 2.4f * 2.4f) continue;
            const ItemDef* rolled = rollItem(racer);
            if (!rolled) break;
            racer.heldItem = rolled;
            box.active = false;
            box.respawnTimer = 6.0f;
            break;
        }
    }
}

const ItemDef* Race::rollItem(const Racer& racer)
{
    if (!items_ || items_->empty()) return nullptr;
    const int fieldSize = static_cast<int>(racers_.size());
    const int place = racer.place > 0 ? racer.place : fieldSize;
    f32 total = 0.0f;
    for (const ItemDef& item : *items_) total += itemWeightFor(item, place, fieldSize);
    if (total <= 0.0f) return &items_->front();
    // Deterministic roll: the same race always deals the same boxes.
    f32 roll = (static_cast<f32>(nextGridRandom() % 10000u) / 10000.0f) * total;
    for (const ItemDef& item : *items_) {
        roll -= itemWeightFor(item, place, fieldSize);
        if (roll <= 0.0f) return &item;
    }
    return &items_->back();
}

void Race::updateProjectiles(f32 dt)
{
    for (Racer& racer : racers_) racer.shieldTimer = maxf(0.0f, racer.shieldTimer - dt);

    for (ProjectileState& projectile : projectiles_) {
        projectile.life -= dt;
        projectile.position += projectile.velocity * dt;
        for (size_t i = 0; i < racers_.size(); ++i) {
            Racer& racer = racers_[i];
            if (static_cast<int>(i) == projectile.owner || racer.finished) continue;
            const Vec3 delta = racer.controller.body().position - projectile.position;
            if (delta.x * delta.x + delta.z * delta.z > 1.4f * 1.4f) continue;
            if (racer.shieldTimer > 0.0f) {
                racer.shieldTimer = maxf(0.0f, racer.shieldTimer - 0.5f);
            } else {
                applyProjectileHit(racer, static_cast<int>(i));
            }
            projectile.life = 0.0f;
            break;
        }
    }

    projectiles_.erase(
        std::remove_if(projectiles_.begin(), projectiles_.end(),
                       [](const ProjectileState& projectile) { return projectile.life <= 0.0f; }),
        projectiles_.end());
}

void Race::applyProjectileHit(Racer& racer, int racerIndex)
{
    KartBody& body = racer.controller.body();
    body.velocity *= 0.35f;
    body.forwardSpeed *= 0.35f;
    body.lateralSpeed *= 0.35f;
    body.boostTimer = 0.0f;
    body.boostTier = 0;
    body.driftCharge = 0.0f;
    body.driftTier = 0;
    body.driftDirection = 0;
    body.drifting = false;
    body.driftAngle = 0.0f;
    body.driftRecoveryTimer = 0.0f;
    // Hit reaction: spin-out + brief stun + invulnerability so the same
    // projectile cannot re-hit a frame later.
    if (body.invulnTimer <= 0.0f) {
        body.spinTimer = 0.7f;
        body.stunTimer = 0.9f;
        body.invulnTimer = 1.4f;
        body.spinDir = body.forwardSpeed >= 0.0f ? 1 : -1;
        pushEvent(RaceEventKind::SpinOut, body.position + Vec3(0.0f, 0.6f, 0.0f), 1.5f, racerIndex);
    } else {
        pushEvent(RaceEventKind::ItemHit, body.position + Vec3(0.0f, 0.6f, 0.0f), 0.6f, racerIndex);
    }
}

void Race::useItem(Racer& racer, int racerIndex, bool backwards)
{
    const ItemDef* item = racer.heldItem;
    if (!item) return;
    racer.heldItem = nullptr;
    ++racer.itemsUsed;
    if (items_) {
        for (size_t i = 0; i < items_->size(); ++i) {
            if (&(*items_)[i] == item) {
                if (i < itemUseCounts_.size()) ++itemUseCounts_[i];
                break;
            }
        }
    }

    switch (item->behaviour) {
    case ItemBehaviour::Boost:
        racer.controller.applyBoost(racer.physics, 3);
        racer.controller.body().boostTimer =
            maxf(racer.controller.body().boostTimer, item->duration);
        racer.controller.body().eventBoost = false;
        pushEvent(RaceEventKind::Boost, racer.controller.body().position, 1.6f, racerIndex);
        break;
    case ItemBehaviour::Shield:
        racer.shieldTimer = maxf(racer.shieldTimer, item->duration);
        break;
    case ItemBehaviour::Projectile: {
        const KartBody& body = racer.controller.body();
        const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
        const Vec3 launchDir = backwards ? -forward : forward;
        ProjectileState projectile;
        projectile.position = body.position + launchDir * 1.6f + Vec3(0.0f, 0.5f, 0.0f);
        projectile.velocity = launchDir * maxf(item->speed, 10.0f);
        projectile.owner = racerIndex;
        projectile.life = 2.5f;
        projectiles_.push_back(projectile);
        break;
    }
    }
}

bool Race::aiWantsItem(const Racer& racer, bool& backwards) const
{
    backwards = false;
    const ItemDef* item = racer.heldItem;
    if (!item) return false;
    const KartBody& body = racer.controller.body();
    const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
    const Vec3 right(std::cos(body.yaw), 0.0f, -std::sin(body.yaw));
    const f32 speed = std::fabs(body.forwardSpeed);
    const f32 aggression = racer.aiAggression;
    const f32 risk = racer.aiRisk;
    const f32 patience = racer.aiPatience;

    // Best forward and rear target in one pass. Finished karts are ignored:
    // projectiles pass through them and they are no longer racing.
    f32 bestAhead = 1e9f;
    f32 bestBehind = 1e9f;
    for (const Racer& other : racers_) {
        if (&other == &racer || other.finished) continue;
        const Vec3 delta = other.controller.body().position - body.position;
        const f32 distance = length(delta);
        if (distance < 1.5f || distance > 42.0f) continue;
        const Vec3 direction = delta * (1.0f / distance);
        const f32 lateral = std::fabs(dot(delta, right));
        if (lateral > 3.2f) continue;
        if (dot(direction, forward) > 0.80f) {
            bestAhead = minf(bestAhead, distance);
        } else if (dot(direction, forward) < -0.80f) {
            bestBehind = minf(bestBehind, distance);
        }
    }

    if (item->behaviour == ItemBehaviour::Boost) {
        // Hold it for a straight, an off-road excursion or a standing start.
        // Firing into a corner wastes the whole boost.
        f32 curvature = 0.0f;
        for (f32 offset = 3.0f; offset <= 24.0f; offset += 3.0f) {
            curvature = maxf(curvature, std::fabs(track_.curvatureAt(racer.arc + offset)));
        }
        // Aggressive racers spend a boost slightly earlier and on gentler
        // bends; patient racers wait for a true straight.
        if (curvature < 0.030f + 0.012f * risk && speed > 5.0f) return true;
        if (speed < 6.0f && !body.airborne) return true;
        if (body.surface != SurfaceType::Road && speed > 3.0f) return true;
        return speed < 4.0f && !body.airborne;
    }

    if (item->behaviour == ItemBehaviour::Shield) {
        // Defensive personalities pop the shield earlier; aggressive ones
        // save it for a bolt that is actually closing in.
        const f32 threatRange = 12.0f + 6.0f * patience;
        for (const ProjectileState& projectile : projectiles_) {
            const Vec3 delta = projectile.position - body.position;
            const f32 distance = length(delta);
            if (distance > threatRange || distance < 0.001f) continue;
            if (dot(projectile.velocity, delta) < 0.0f) return true;
            if (distance < 5.5f) return true;
        }
        for (const Racer& other : racers_) {
            if (&other == &racer || other.finished) continue;
            const Vec3 delta = other.controller.body().position - body.position;
            const f32 distance = length(delta);
            if (distance > 5.5f + 2.0f * patience || distance < 0.001f) continue;
            // A rival level or behind is a defensive threat.
            if (dot(delta, forward) < 1.0f) return true;
        }
        return false;
    }

    // Projectile: prefer a clean forward shot. If a rival is closing from
    // behind, fire backwards rather than wasting the item.
    if (bestAhead < 40.0f + 8.0f * aggression) return true;
    if (bestBehind < 16.0f + 5.0f * risk) {
        backwards = true;
        return true;
    }
    return false;
}

const ItemDef* Race::playerHeldItem() const
{
    if (racers_.empty()) return nullptr;
    return racers_[static_cast<size_t>(playerIndex_)].heldItem;
}

f32 Race::playerShieldRemaining() const
{
    if (racers_.empty()) return 0.0f;
    return racers_[static_cast<size_t>(playerIndex_)].shieldTimer;
}

void Race::respawn(int racerIndex)
{
    if (racerIndex < 0 || racerIndex >= static_cast<int>(racers_.size())) return;
    Racer& racer = racers_[racerIndex];
    const f32 arc = racer.arc + 2.0f;
    const Vec3 position = track_.pointAt(arc);
    const Vec3 forward = track_.forwardAt(arc);
    racer.controller.reset(position, std::atan2(forward.x, forward.z));
    racer.prevArc = arc;
    racer.arc = arc;
    racer.stuckTimer = 0.0f;
    racer.respawns += 1;
}

bool Race::allFinished() const
{
    for (const Racer& racer : racers_) {
        if (!racer.finished) return false;
    }
    return true;
}

int Race::playerPlace() const
{
    if (racers_.empty()) return 0;
    return racers_[static_cast<size_t>(playerIndex_)].place;
}

int Race::playerRespawns() const
{
    if (racers_.empty()) return 0;
    return racers_[static_cast<size_t>(playerIndex_)].respawns;
}

} // namespace ok
