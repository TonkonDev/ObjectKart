#pragma once

#include "Audio/KartAudio.h"
#include "Content/ContentRegistry.h"
#include "Game/KartVisual.h"
#include "Game/TrackMesh.h"
#include "Gameplay/CharacterVisual.h"
#include "Gameplay/Effects.h"
#include "Gameplay/Race.h"
#include "Gameplay/SkidMarks.h"
#include "Platform/Platform.h"
#include "Rendering/Camera.h"
#include "Rendering/Renderer.h"
#include "UI/UiRenderer.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ok {

class GameApp {
public:
    enum class State {
        MainMenu,
        CharacterSelect,
        Settings,
        Race,
        Results,
    };

    bool init(Platform& platform, Renderer& renderer);
    void shutdown();

    void update(f32 dt);
    void render();

    bool quitRequested() const { return quit_; }
    State state() const { return state_; }

    // Used by --smoke-test to exercise the full render path without input.
    bool startRaceForTest() { return startRace(); }

    // 3DS loads sounds one per frame after the menu is visible, so a large
    // recorded WAV cannot freeze the boot screen while it is converted.
    void updateAudioLoading();
    void debugDumpCamera() const;

private:
    enum class MenuItem {
        StartRace,
        SelectRacers,
        Settings,
        Exit,
        Count,
    };

    Platform* platform_ = nullptr;
    Renderer* renderer_ = nullptr;
    UiRenderer ui_;
    ContentRegistry content_;
    bool contentLoaded_ = false;
    bool audioLoaded_ = false;
    size_t audioLoadIndex_ = 0;
    std::vector<std::pair<std::string, std::string>> pendingAudio_;

    State state_ = State::MainMenu;
    bool quit_ = false;
    bool paused_ = false;
    int menuIndex_ = 0;
    int settingsIndex_ = 0;
    int resolutionIndex_ = 0;
    int pauseIndex_ = 0;
    int charIndex_ = 0;
    int setupRow_ = 0;
    int difficultyIndex_ = 1;  // 0 easy, 1 normal, 2 hard
    int trackIndex_ = 0;
    int participants_ = 8;
    int lapSetting_ = 3;
    f32 itemPressBuffer_ = 0.0f;
    f32 itemHoldTime_ = 0.0f;
    bool itemWasHeld_ = false;
    bool itemHoldFired_ = false;
    bool hadItem_ = false;
    bool showOverlay_ = false;
    // Directional sunlight plus one cheap dynamic shadow cascade around the
    // player's kart. Persisted in settings.json and toggleable in Settings.
    bool sunShadows_ = true;
    // Joke "potato mode": low-res Mode 7 floor with billboard karts. Physics,
    // collisions and the camera stay exactly the same.
    bool pseudo3D_ = false;
    Vec3 pseudoTrackMin_;
    f32 pseudoTrackSize_ = 1.0f;
    TextureHandle itemSprite_ = kInvalidTexture;
    TextureHandle projectileSprite_ = kInvalidTexture;
    // Close follow camera: the base distance is small so the kart, the road
    // ahead and the rivals all stay readable on a 400x240 screen.
    f32 cameraDistance_ = 5.0f;
    std::string selectedCharacterId_;
    // Character ids allowed to appear as AI rivals. The player's own character
    // is ignored here, so changing the player adapts the rival pool.
    std::vector<std::string> enabledRivalIds_;
    bool rivalSelectActive_ = false;
    int rivalCursor_ = 0;
    std::string lastError_;

    std::unique_ptr<Race> race_;
    MeshHandle itemBoxMesh_ = kInvalidMesh;
    MeshHandle projectileMesh_ = kInvalidMesh;
    TrackVisual trackVisual_;
    std::vector<std::unique_ptr<KartVisual>> kartVisuals_;
    std::vector<std::unique_ptr<CharacterVisual>> characterVisuals_;
    // Per-frame copy of the kart bodies, shared by the skid marks and the
    // continuous effects so both run for the race and the replay.
    std::vector<KartBody> effectBodies_;
    // Reused by renderRace for the shadow pass and the visible kart pass so
    // interpolation is computed once and no vector is allocated per frame.
    std::vector<KartBody> renderBodies_;

    // Ghost replay (time trial style) for the current track.
    struct GhostSample { f32 time = 0.0f; Vec3 position; f32 yaw = 0.0f; };
    std::vector<GhostSample> ghostSamples_;
    std::vector<GhostSample> ghostRecording_;
    std::unique_ptr<KartVisual> ghostVisual_;
    std::unique_ptr<CharacterVisual> ghostCharacter_;
    bool hasGhost_ = false;
    bool ghostSaved_ = false;

    // Last-seconds replay shown on the Results screen from several angles.
    // The whole body is recorded, not just position/yaw, so the replayed karts
    // drive their visuals, effects and audio instead of standing still.
    struct ReplaySample {
        f32 time = 0.0f;
        KartBody body;
    };
    bool replayActive_ = false;
    f32 replayTime_ = 0.0f;
    f32 replayFinishTime_ = 0.0f;
    int replayAngleIndex_ = 0;
    f32 replayAngleTimer_ = 0.0f;
    Vec3 replayPosition_;
    f32 replayYaw_ = 0.0f;
    std::vector<KartBody> replayBodies_;
    std::vector<std::vector<ReplaySample>> kartReplayRecording_;
    std::vector<DriveState> replayAudioStates_;
    void updateReplayCamera(f32 dt);
    void updateReplayEffects(f32 dt);
    Camera camera_;
    ParticleSystem particles_;
    SkidMarks skidMarks_;
    f32 raceUiTime_ = 0.0f;
    // Free-running clock for menu animation.
    f32 uiTime_ = 0.0f;
    f32 goTimer_ = 0.0f;

    // Audio: one director for the driving mix, one adapter to the backend.
    KartAudio kartAudio_;
    PlatformAudioSink audioSink_;
    AudioMixSettings audioMix_;
    f32 masterVolume_ = 0.90f;
    f32 musicVolume_ = 0.70f;
    f32 sfxVolume_ = 0.80f;
    f32 engineVolume_ = 0.85f;

    // Camera state is smoothed separately from the kart so fixed-step motion
    // never shows up as jitter.
    Vec3 cameraFocus_;
    f32 cameraYaw_ = 0.0f;
    f32 cameraFov_ = 57.0f;
    f32 cameraShake_ = 0.0f;
    // Short FOV punches: a boost widens the view, a hit tightens it. Both
    // decay in under half a second so the effect reads as a kick, not a zoom.
    f32 boostFovPunch_ = 0.0f;
    f32 hitFovPunch_ = 0.0f;
    f32 cameraBank_ = 0.0f;
    f32 lookBehindBlend_ = 0.0f;
    f32 smokeTimer_ = 0.0f;
    f32 flameTimer_ = 0.0f;
    int lastDriftTier_ = 0;
    bool wasDrifting_ = false;
    f32 playerAccel_ = 0.0f;
    u32 rngState_ = 0x9e3779b9u;

    std::vector<size_t> characterDrawOrder_;
    std::vector<f32> charDistSq_;

    f32 frameMs_ = 0.0f;
    f32 updateMs_ = 0.0f;
    f32 averageFps_ = 60.0f;

    bool startRace();
    void stopRace();
    void updateMenu();
    void updateCharacterSelect();
    void updateSettings();
    void updateRace(f32 dt);
    void updateResults(f32 dt);
    void updateCamera(f32 dt, bool snap);
    void updateCharacterEmotions();
    // Body state interpolated between the last two fixed simulation steps, so
    // camera and sprite anchors move in step with interpolated karts.
    KartBody visualBody(const Racer& racer) const;

    // Settings persistence (PC user data). Safe no-ops if the file is missing.
    void loadSettings();
    void saveSettings();
    void loadAudio();
    void queueAudioFor3DS();
    void applyAudioVolumes();
    void saveGhost();
    void emitRaceEffects(f32 dt);
    void emitDrivingEffects(f32 dt, const std::vector<KartBody>& bodies, int playerIndex, bool replay);
    void trackSkidMarks(const std::vector<KartBody>& bodies);
    void shakeCamera(f32 amount);
    f32 random01();
    std::string glyphHint(InputGlyph glyph) const;

    void renderMenu();
    void renderCharacterSelect();
    void renderSettings();
    void renderRace();
    void renderRacePseudo();
    void gatherRenderBodies();
    bool buildPseudoSprites(std::string& error);
    void renderRaceHud();
    void renderPauseOverlay();
    void renderResults();
    void renderOverlay();
    void renderMinimap();
    void drawPanel(f32 x, f32 y, f32 w, f32 h, const Color& fill, const Color& borderColor);

    int availableRacers() const;
    int enabledRivalCount() const;
    bool isRivalEnabled(const std::string& id) const;
    void toggleRival(const std::string& id);
    const CharacterDef* selectedCharacter() const;
    std::string formatTime(f32 seconds) const;
    f32 uiScale() const;
};

} // namespace ok
