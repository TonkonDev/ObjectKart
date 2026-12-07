#pragma once

#include "Content/ContentRegistry.h"
#include "Gameplay/KartPhysics.h"
#include "Gameplay/Track.h"

#include <string>
#include <vector>

namespace ok {

struct RaceConfig {
    int participants = 8;
    int laps = 3;
    std::string trackId;
    std::string playerCharacterId;
    // Character ids the player allowed as rivals. Empty means every character
    // except the player's is eligible.
    std::vector<std::string> rivalCharacterIds;
    bool playerAutopilot = false;
    // 0.9 = easy, 1.0 = normal, 1.08 = hard. Applied to AI speed, cornering
    // commitment and aggression; the player kart is never scaled.
    f32 aiDifficulty = 1.0f;
};

enum class RaceState {
    Countdown,
    Racing,
    Finished,
};

// Gameplay-facing feedback events (particles, camera shake). The simulation
// never depends on them, so they can be dropped on a constrained platform.
enum class RaceEventKind {
    KartBump,
    WallHit,
    Boost,
    Landing,
    ItemHit,
    SpinOut,
};

struct RaceEvent {
    RaceEventKind kind = RaceEventKind::KartBump;
    Vec3 position;
    f32 magnitude = 0.0f;
    int racer = -1;
};

struct ItemBoxState {
    f32 arc = 0.0f;
    f32 lateral = 0.0f;
    f32 respawnTimer = 0.0f;
    bool active = true;
};

struct ProjectileState {
    Vec3 position;
    Vec3 velocity;
    int owner = -1;
    f32 life = 0.0f;
};

struct Racer {
    const CharacterDef* character = nullptr;
    const KartDef* kart = nullptr;
    KartPhysicsDef physics;
    KartController controller;
    bool isPlayer = false;

    int lap = 1;
    int checkpointIndex = 0;
    f32 arc = 0.0f;
    f32 prevArc = 0.0f;
    f32 progress = 0.0f;

    bool finished = false;
    f32 finishTime = 0.0f;
    int place = 0;
    f32 stuckTimer = 0.0f;
    int respawns = 0;
    f32 aiLane = 0.0f;
    f32 aiSkill = 1.0f;
    f32 aiAggression = 1.0f;
    f32 aiDriftBias = 1.0f;
    f32 aiCornerBias = 1.0f;
    f32 aiRisk = 0.5f;          // willingness to take passing/shortcut risks
    f32 aiPatience = 0.5f;      // how long the AI waits for a clean overtake
    f32 aiDriftCooldown = 0.0f;
    f32 aiDriftHold = 0.0f;
    f32 aiSteer = 0.0f;
    f32 aiLaneSmooth = 0.0f;
    f32 aiPrevYaw = 0.0f;
    f32 aiNoisePhase = 0.0f;   // deterministic "human error" oscillator

    const ItemDef* heldItem = nullptr;
    f32 shieldTimer = 0.0f;
    int itemsUsed = 0;
};

// Owns the simulation for one race. Knows about splines, karts and progress,
// never about specific characters or shows.
class Race {
public:
    bool setup(const ContentRegistry& content, const TrackDef& trackDef, const RaceConfig& config,
               std::string& error);
    void update(f32 dt, const KartInput& playerInput);

    void respawn(int racerIndex);

    RaceState state() const { return state_; }
    f32 countdownRemaining() const { return countdown_; }
    f32 raceTime() const { return raceTime_; }
    // Fraction of the current fixed step already simulated (0..1). Used to
    // interpolate kart transforms between 60 Hz steps so motion stays smooth
    // at non-60 Hz render rates.
    f32 renderAlpha() const { return clampf(accumulator_ / (1.0f / 60.0f), 0.0f, 1.0f); }
    int lapCount() const { return config_.laps; }
    int playerIndex() const { return playerIndex_; }
    int playerRespawns() const;
    const std::vector<Racer>& racers() const { return racers_; }
    const std::vector<int>& standings() const { return standings_; }
    const std::vector<ItemBoxState>& itemBoxes() const { return itemBoxes_; }
    const std::vector<ProjectileState>& projectiles() const { return projectiles_; }
    const ItemDef* playerHeldItem() const;
    f32 playerShieldRemaining() const;
    const Track& track() const { return track_; }
    const RaceConfig& config() const { return config_; }
    const std::vector<RaceEvent>& events() const { return events_; }
    const std::vector<int>& itemUseCounts() const { return itemUseCounts_; }
    void clearEvents() { events_.clear(); }
    bool playerFinished() const { return playerFinished_; }
    bool playerResultsReady() const
    {
        // Never wait on raceTime_ alone: when every kart finishes close
        // together the race clock stops before the delay elapses and the
        // leaderboard would never appear.
        return playerFinished_ &&
               (state_ == RaceState::Finished || raceTime_ > playerFinishTime_ + 2.5f);
    }
    bool allFinished() const;
    int playerPlace() const;
    f32 playerFinishTime() const { return playerFinishTime_; }

private:
    Track track_;
    RaceConfig config_;
    std::vector<Racer> racers_;
    std::vector<int> standings_;
    RaceState state_ = RaceState::Countdown;
    f32 countdown_ = 0.0f;
    f32 raceTime_ = 0.0f;
    f32 accumulator_ = 0.0f;
    int finishedCount_ = 0;
    bool playerFinished_ = false;
    f32 playerFinishTime_ = 0.0f;
    int playerIndex_ = 0;
    const std::vector<ItemDef>* items_ = nullptr;
    std::vector<ItemBoxState> itemBoxes_;
    std::vector<ProjectileState> projectiles_;
    std::vector<RaceEvent> events_;
    std::vector<int> itemUseCounts_;
    u32 gridRng_ = 0x9e3779b9u;

    void spawnGrid(const ContentRegistry& content);
    u32 nextGridRandom();
    void spawnItemBoxes();
    void updateItemBoxes(f32 dt);
    const ItemDef* rollItem(const Racer& racer);
    void updateProjectiles(f32 dt);
    void useItem(Racer& racer, int racerIndex, bool backwards = false);
    void applyProjectileHit(Racer& racer, int racerIndex);
    void simulateStep(f32 dt, const KartInput& playerInput);
    void updateRacer(Racer& racer, const KartInput& input, f32 dt);
    void updateProgress(Racer& racer);
    void updatePlaces();
    void collideRacers();
    void pushEvent(RaceEventKind kind, const Vec3& position, f32 magnitude, int racer);
    void finishRacer(Racer& racer);
    KartInput aiInput(Racer& racer, f32 dt);
    bool aiWantsItem(const Racer& racer, bool& backwards) const;
    SurfaceType surfaceFor(const TrackQuery& query) const;
};

} // namespace ok
