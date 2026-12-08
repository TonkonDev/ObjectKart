#include "GameApp.h"

#include "Core/FileIO.h"
#include "Core/Json.h"
#include "Core/Log.h"
#include "Gameplay/PlaceholderArt.h"
#include "Rendering/MeshBuilder.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ok {

namespace {
constexpr f32 kItemPressBufferSeconds = 0.35f;
constexpr f32 kItemHoldBackwardsSeconds = 1.0f;
// Seconds of full kart state kept for the results replay.
constexpr f32 kReplayWindowSeconds = 6.0f;
} // namespace

namespace {

const Color kWhite(0.96f, 0.97f, 1.0f);
const Color kDim(0.62f, 0.66f, 0.76f);
const Color kAccent(0.98f, 0.72f, 0.22f);
const Color kPanel(0.07f, 0.09f, 0.14f, 0.88f);
const Color kPanelBorder(0.35f, 0.62f, 0.95f, 0.9f);
const Color kBackground(0.06f, 0.08f, 0.13f);

const char* kDifficultyNames[] = {"EASY", "NORMAL", "HARD"};
const f32 kDifficultyScales[] = {0.90f, 1.04f, 1.08f};

const char* difficultyName(int index)
{
    return kDifficultyNames[std::max(0, std::min(2, index))];
}

f32 difficultyScale(int index)
{
    return kDifficultyScales[std::max(0, std::min(2, index))];
}

// Ghost replays sit next to the executable. Only the track id is sanitised, so
// the ".json" extension survives and the file still reads as JSON outside the
// game.
std::string ghostPathForTrack(const std::string& trackId)
{
    std::string name = "ghost_";
    for (char c : trackId) {
        const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '_' || c == '-';
        name += safe ? c : '_';
    }
    name += ".json";
    return name;
}

// Recursively registers every .wav (effects) and .ogg (music) under `dir` with
// its file stem as the sound id, so nested pack layouts (Packs/<id>/Music and
// Packs/<id>/Sounds) are picked up. Directory walking goes through
// ok::fileio::listDirectory so the same code path runs on every platform
// (Windows/MSVC, MinGW, Linux, macOS, 3DS/ROMFS).
void loadAudioFilesInDir(Platform& platform, const std::string& dir, int& loaded)
{
    const std::vector<fileio::DirEntry> entries = fileio::listDirectory(dir);
    for (const fileio::DirEntry& entry : entries) {
        const std::string full = fileio::join(dir, entry.name);
        if (entry.isDirectory) {
            loadAudioFilesInDir(platform, full, loaded);
            continue;
        }

        const std::string ext = fileio::extensionOf(entry.name);
        const bool isWav = ext == "wav" || ext == "WAV";
        const bool isOgg = ext == "ogg" || ext == "OGG" || ext == "oga" || ext == "OGA";
        if (!isWav && !isOgg) continue;

        // Generated placeholders were bare 44-byte headers with no samples.
        // Skip them instead of warning at load, for either format.
        if (entry.size < 200) continue;

        const std::string id = entry.name.substr(0, entry.name.size() - ext.size() - 1);
        platform.loadSound(id, full);
        ++loaded;
    }
}

#ifdef OK_3DS
// Music is Ogg Vorbis. Queue it alongside the recorded SFX so the menu is
// presented before the decoder spends time on a multi-megabyte track.
void queueOggsInDir(const std::string& dir,
                    std::vector<std::pair<std::string, std::string>>& out)
{
    for (const fileio::DirEntry& entry : fileio::listDirectory(dir)) {
        const std::string full = fileio::join(dir, entry.name);
        if (entry.isDirectory) {
            queueOggsInDir(full, out);
            continue;
        }
        const std::string ext = fileio::extensionOf(entry.name);
        const bool isOgg = ext == "ogg" || ext == "OGG" || ext == "oga" || ext == "OGA";
        if (!isOgg || entry.size < 200) continue;
        out.emplace_back(entry.name.substr(0, entry.name.size() - ext.size() - 1), full);
    }
}
#endif

struct SoundAlias {
    const char* id;
    const char* file;
};

const SoundAlias kKartSoundAliases[] = {
    // Engine: one recorded loop per gear, plus the launch variant.
    // The recordings ship as Ogg Vorbis, decoded at their exact length so the
    // loops stay seamless (a 30 MB WAV set made the web build crawl on mobile).
    {"engine_gear0", "Muscle_Car_Gear0 (Loop).ogg"},
    {"engine_gear0_accel", "Muscle_Car_Gear0_Accelerate (Loop).ogg"},
    {"engine_gear1", "Muscle_Car_Gear1 (Loop).ogg"},
    {"engine_gear2", "Muscle_Car_Gear2 (Loop).ogg"},
    {"engine_gear3", "Muscle_Car_Gear3 (Loop).ogg"},
    {"engine_gear4", "Muscle_Car_Gear4 (Loop).ogg"},
    {"engine_gear5", "Muscle_Car_Gear5 (Loop).ogg"},
    {"engine_gear6", "Muscle_Car_Gear6 (Loop).ogg"},
    {"gearshift_1", "Muscle_Car_ChangeGear-001.ogg"},
    {"gearshift_2", "Muscle_Car_ChangeGear-002.ogg"},
    {"gearshift_3", "Muscle_Car_ChangeGear-003.ogg"},
    {"gearshift_4", "Muscle_Car_ChangeGear-004.ogg"},
    {"gearshift_5", "Muscle_Car_ChangeGear-005.ogg"},
    // Tyres: one seamless recorded loop carries drift scrub, brake scrub
    // and spin-outs, so those states crossfade in level instead of
    // retriggering a sample.
    {"tyre_loop", "Grinding (Loop).ogg"},
    // Drift entry screech.
    {"Tire_Screech-001", "Tire_Screech-001.ogg"},
    {"Tire_Screech-002", "Tire_Screech-002.ogg"},
    {"Tire_Screech-003", "Tire_Screech-003.ogg"},
    {"Tire_Screech-004", "Tire_Screech-004.ogg"},
    // Impacts.
    {"wall_hit", "Crash_Hard-001.ogg"},
    {"wall_hit2", "Crash_Hard-002.ogg"},
    {"collision", "Crash_Hard-003.ogg"},
    {"collision2", "Crash_Hard-004.ogg"},
};

} // namespace

bool GameApp::init(Platform& platform, Renderer& renderer)
{
    platform_ = &platform;
    renderer_ = &renderer;

    loadSettings();
    renderer_->setSunEnabled(sunShadows_);

    std::string error;
    if (!ui_.init(renderer, error)) {
        log::error(error);
        return false;
    }

    contentLoaded_ = content_.load(platform.contentRoot());
    if (!contentLoaded_) {
        lastError_ = "Content failed to load; see console for details.";
    }

#ifdef OK_3DS
    // Do not touch the large recorded WAVs until the menu has been presented.
    queueAudioFor3DS();
#else
    loadAudio();
#endif
    audioSink_.setPlatform(platform_);
    kartAudio_.init(&audioSink_);
    applyAudioVolumes();

    if (!content_.characters().empty()) {
        selectedCharacterId_ = content_.characters().front().id;
        enabledRivalIds_.clear();
        for (const CharacterDef& character : content_.characters()) {
            enabledRivalIds_.push_back(character.id);
        }
    }
    participants_ = std::min(8, availableRacers());
    if (participants_ < 2) participants_ = 2;
    lapSetting_ = content_.tracks().empty() ? 3 : content_.tracks().front().laps;

    MeshBuilder itemBuilder;
    itemBuilder.addBox(Vec3(0, 0, 0), Vec3(0.40f, 0.40f, 0.40f), Color(0.98f, 0.78f, 0.25f));
    itemBuilder.addBox(Vec3(0, 0.40f, 0), Vec3(0.14f, 0.14f, 0.14f), Color(1.0f, 0.95f, 0.7f));
    itemBoxMesh_ = renderer_->createMesh(itemBuilder.data().vertices, itemBuilder.data().indices);

    MeshBuilder projectileBuilder;
    projectileBuilder.addBox(Vec3(0, 0, 0), Vec3(0.18f, 0.18f, 0.18f),
                             Color(0.98f, 0.55f, 0.18f));
    projectileMesh_ =
        renderer_->createMesh(projectileBuilder.data().vertices, projectileBuilder.data().indices);

    if (!particles_.init(*renderer_, error)) {
        log::error(error);
    }
    if (!skidMarks_.init(*renderer_, error)) {
        log::error(error);
    }
    if (!buildPseudoSprites(error)) {
        log::warn("pseudo-3D sprites: " + error);
    }

    platform.setWindowTitle(content_.brand().displayName + " - " + content_.brand().subtitle);
    log::info("engine ready (" + std::string(platformKindName(platform.kind())) + ")");
    return true;
}

void GameApp::shutdown()
{
    stopRace();
    if (ghostVisual_) { ghostVisual_->shutdown(*renderer_); ghostVisual_.reset(); }
    if (ghostCharacter_) { ghostCharacter_->shutdown(*renderer_); ghostCharacter_.reset(); }
    if (itemBoxMesh_ != kInvalidMesh) renderer_->destroyMesh(itemBoxMesh_);
    if (projectileMesh_ != kInvalidMesh) renderer_->destroyMesh(projectileMesh_);
    itemBoxMesh_ = kInvalidMesh;
    projectileMesh_ = kInvalidMesh;
    particles_.shutdown(*renderer_);
    skidMarks_.shutdown(*renderer_);
    if (itemSprite_ != kInvalidTexture) renderer_->destroyTexture(itemSprite_);
    if (projectileSprite_ != kInvalidTexture) renderer_->destroyTexture(projectileSprite_);
    itemSprite_ = projectileSprite_ = kInvalidTexture;
    ui_.shutdown(*renderer_);
}

int GameApp::availableRacers() const
{
    // The field is the player plus the chosen rivals, capped at eight karts.
    // At least two karts keep the race meaningful when the roster is tiny.
    return std::max(2, std::min(8, enabledRivalCount() + 1));
}

int GameApp::enabledRivalCount() const
{
    int count = 0;
    for (const std::string& id : enabledRivalIds_) {
        if (id == selectedCharacterId_) continue;
        if (content_.findCharacter(id)) ++count;
    }
    return count;
}

bool GameApp::isRivalEnabled(const std::string& id) const
{
    return std::find(enabledRivalIds_.begin(), enabledRivalIds_.end(), id) !=
           enabledRivalIds_.end();
}

void GameApp::toggleRival(const std::string& id)
{
    if (id == selectedCharacterId_) return;
    const bool enabled = isRivalEnabled(id);
    if (enabled) {
        // Keep one rival available: a race needs at least one opponent.
        if (enabledRivalCount() <= 1) return;
        enabledRivalIds_.erase(std::find(enabledRivalIds_.begin(), enabledRivalIds_.end(), id));
    } else {
        enabledRivalIds_.push_back(id);
    }
    participants_ = std::max(1, std::min(availableRacers(), participants_));
}

const CharacterDef* GameApp::selectedCharacter() const
{
    const CharacterDef* character = content_.findCharacter(selectedCharacterId_);
    if (!character && !content_.characters().empty()) return &content_.characters().front();
    return character;
}

f32 GameApp::uiScale() const
{
    if (!renderer_ || renderer_->height() <= 0) return 1.0f;
    return static_cast<f32>(renderer_->height()) / 720.0f;
}

std::string GameApp::formatTime(f32 seconds) const
{
    if (seconds < 0.0f) seconds = 0.0f;
    const int minutes = static_cast<int>(seconds) / 60;
    const f32 rest = seconds - static_cast<f32>(minutes * 60);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%d:%05.2f", minutes, static_cast<double>(rest));
    return std::string(buffer);
}

void GameApp::update(f32 dt)
{
    const auto start = std::chrono::high_resolution_clock::now();
    frameMs_ = dt * 1000.0f;
    if (dt > 0.0001f) {
        averageFps_ = lerpf(averageFps_, 1.0f / dt, 0.05f);
    }

    const InputState& input = platform_->input();
    if (input.toggleDebugPressed) showOverlay_ = !showOverlay_;
    if (input.togglePseudo3DPressed) {
        pseudo3D_ = !pseudo3D_;
        saveSettings();
    }
    if (input.quitRequested) quit_ = true;

    // Free-running clock for menu and replay animation. Clamped so a hitch
    // cannot make the menu jump.
    uiTime_ += minf(dt, 0.1f);

    switch (state_) {
    case State::MainMenu: updateMenu(); break;
    case State::CharacterSelect: updateCharacterSelect(); break;
    case State::Settings: updateSettings(); break;
    case State::Race: updateRace(dt); break;
            case State::Results: updateResults(dt); break;
    }

    // One audio pass per frame for the whole driving mix: engine, tyres and
    // opponent karts. Menus let the director fade the driving loops out.
    const InputState& drivingInput = platform_->input();
    const bool raceAudioActive = (state_ == State::Race && !paused_) ||
                                 (state_ == State::Results && replayActive_);
    const bool replayAudio = state_ == State::Results && replayActive_ &&
                             !replayAudioStates_.empty();
    if (replayAudio) {
        // Follow the replay, not the simulation: the race behind the results
        // screen is over, so its engines are silent and parked.
        kartAudio_.updateFromStates(dt, replayAudioStates_,
                                    race_ ? race_->playerIndex() : 0, true, true, 0.0f, 0.0f);
    } else {
        kartAudio_.update(dt, race_.get(), raceAudioActive,
                          drivingInput.throttle, drivingInput.brake);
    }

    const auto end = std::chrono::high_resolution_clock::now();
    updateMs_ = std::chrono::duration<f32, std::milli>(end - start).count();
}

void GameApp::updateMenu()
{
    const InputState& input = platform_->input();
    const int itemCount = static_cast<int>(MenuItem::Count);

    if (input.upPressed) menuIndex_ = (menuIndex_ + itemCount - 1) % itemCount;
    if (input.downPressed) menuIndex_ = (menuIndex_ + 1) % itemCount;

    if (menuIndex_ == static_cast<int>(MenuItem::SelectRacers)) {
        if (input.leftPressed)             participants_ = std::max(1, participants_ - 1);
        if (input.rightPressed) participants_ = std::min(availableRacers(), participants_ + 1);
    }

    if (input.confirmPressed) {
        switch (static_cast<MenuItem>(menuIndex_)) {
        case MenuItem::StartRace:
            charIndex_ = 0;
            if (selectedCharacter()) {
                for (size_t i = 0; i < content_.characters().size(); ++i) {
                    if (content_.characters()[i].id == selectedCharacterId_) {
                        charIndex_ = static_cast<int>(i);
                        break;
                    }
                }
            }
            setupRow_ = 0;
            trackIndex_ = std::max(0, std::min(static_cast<int>(content_.tracks().size()) - 1,
                                               trackIndex_));
            state_ = State::CharacterSelect;
            break;
        case MenuItem::SelectRacers:
            startRace();
            break;
        case MenuItem::Settings:
            settingsIndex_ = 0;
            state_ = State::Settings;
            break;
        case MenuItem::Exit:
            quit_ = true;
            break;
        case MenuItem::Count:
            break;
        }
    }
}

void GameApp::updateCharacterSelect()
{
    const InputState& input = platform_->input();
    const int count = static_cast<int>(content_.characters().size());
    const int trackCount = static_cast<int>(content_.tracks().size());
    if (count == 0) {
        state_ = State::MainMenu;
        return;
    }

    auto rivalCandidates = [&]() {
        std::vector<size_t> indices;
        for (size_t i = 0; i < content_.characters().size(); ++i) {
            if (content_.characters()[i].id != selectedCharacterId_) indices.push_back(i);
        }
        return indices;
    };

    // Roster editor: up/down picks a rival, confirm toggles it, back closes.
    if (rivalSelectActive_) {
        const std::vector<size_t> candidates = rivalCandidates();
        if (candidates.empty()) {
            rivalSelectActive_ = false;
        } else {
            const int candidateCount = static_cast<int>(candidates.size());
            rivalCursor_ = std::max(0, std::min(candidateCount - 1, rivalCursor_));
            if (input.upPressed) rivalCursor_ = (rivalCursor_ + candidateCount - 1) % candidateCount;
            if (input.downPressed) rivalCursor_ = (rivalCursor_ + 1) % candidateCount;
            if (input.confirmPressed) {
                toggleRival(content_.characters()[candidates[static_cast<size_t>(rivalCursor_)]].id);
            }
            if (input.backPressed) rivalSelectActive_ = false;
            return;
        }
    }

    const int rows = 6;
    if (input.upPressed) setupRow_ = (setupRow_ + rows - 1) % rows;
    if (input.downPressed) setupRow_ = (setupRow_ + 1) % rows;

    if (input.leftPressed || input.rightPressed) {
        const int direction = input.rightPressed ? 1 : -1;
        switch (setupRow_) {
        case 0:
            charIndex_ = (charIndex_ + direction + count) % count;
            selectedCharacterId_ = content_.characters()[static_cast<size_t>(charIndex_)].id;
            // The new player may have been the only enabled rival; restore the
            // rest of the roster so the race still has opponents.
            if (enabledRivalCount() == 0) {
                enabledRivalIds_.clear();
                for (const CharacterDef& other : content_.characters()) {
                    if (other.id != selectedCharacterId_) enabledRivalIds_.push_back(other.id);
                }
            }
            participants_ = std::max(1, std::min(availableRacers(), participants_));
            break;
        case 1:
            difficultyIndex_ = std::max(0, std::min(2, difficultyIndex_ + direction));
            break;
        case 2:
            if (trackCount > 0) {
                trackIndex_ = (trackIndex_ + direction + trackCount) % trackCount;
            }
            break;
        case 3:
            participants_ = std::max(1, std::min(availableRacers(), participants_ + direction));
            break;
        default:
            break;
        }
    }

    if (input.confirmPressed) {
        selectedCharacterId_ = content_.characters()[static_cast<size_t>(charIndex_)].id;
        if (setupRow_ == 4) {
            rivalSelectActive_ = true;
            rivalCursor_ = 0;
        } else {
            startRace();
        }
    }
    if (input.backPressed) state_ = State::MainMenu;
}

void GameApp::updateSettings()
{
    const InputState& input = platform_->input();
    const int itemCount = 13;
    if (input.upPressed) settingsIndex_ = (settingsIndex_ + itemCount - 1) % itemCount;
    if (input.downPressed) settingsIndex_ = (settingsIndex_ + 1) % itemCount;

    bool changed = false;
    // 5% steps: fine enough to balance by ear, coarse enough to move with a
    // d-pad. The backend smooths the bus, so a step is heard as a glide.
    auto stepVolume = [&](f32& value) {
        if (input.leftPressed && value > 0.0f) {
            value = maxf(0.0f, value - 0.05f);
            changed = true;
        }
        if (input.rightPressed && value < 1.0f) {
            value = minf(1.0f, value + 0.05f);
            changed = true;
        }
    };

    switch (settingsIndex_) {
    case 0: stepVolume(masterVolume_); break;
    case 1: stepVolume(musicVolume_); break;
    case 2: stepVolume(sfxVolume_); break;
    case 3: stepVolume(engineVolume_); break;
    case 4:
        if (input.leftPressed || input.rightPressed || input.confirmPressed) {
            showOverlay_ = !showOverlay_;
            changed = true;
        }
        break;
    case 5:
        if (input.leftPressed) {
            cameraDistance_ = maxf(3.0f, cameraDistance_ - 0.6f);
            changed = true;
        }
        if (input.rightPressed) {
            cameraDistance_ = minf(9.0f, cameraDistance_ + 0.6f);
            changed = true;
        }
        break;
    case 6:
        if (input.leftPressed) {
            lapSetting_ = std::max(1, lapSetting_ - 1);
            changed = true;
        }
        if (input.rightPressed) {
            lapSetting_ = std::min(9, lapSetting_ + 1);
            changed = true;
        }
        break;
    case 7:
        if (input.leftPressed || input.rightPressed || input.confirmPressed) {
            platform_->setInputPreset(platform_->inputPreset() == InputPreset::MarioKart
                                          ? InputPreset::Triggers
                                          : InputPreset::MarioKart);
            changed = true;
        }
        break;
    case 8:
        if (input.leftPressed || input.rightPressed || input.confirmPressed) {
            sunShadows_ = !sunShadows_;
            renderer_->setSunEnabled(sunShadows_);
            changed = true;
        }
        break;
    case 9:
        if (input.leftPressed || input.rightPressed || input.confirmPressed) {
            pseudo3D_ = !pseudo3D_;
            changed = true;
        }
        break;
    case 10: {
#if defined(OK_3DS) || defined(OK_VITA)
        // The 3DS/Vita display is fixed at its native resolution.
        break;
#else
        // Resolution (PC only).
        static const int kRes[][2] = {{1280,720},{1600,900},{1920,1080},{2560,1440}};
        const int resCount = 4;
        if (input.leftPressed) resolutionIndex_ = (resolutionIndex_ + resCount - 1) % resCount;
        if (input.rightPressed) resolutionIndex_ = (resolutionIndex_ + 1) % resCount;
        if (input.confirmPressed) {
            platform_->setWindowSize(kRes[resolutionIndex_][0], kRes[resolutionIndex_][1]);
            renderer_->resize(kRes[resolutionIndex_][0], kRes[resolutionIndex_][1]);
            changed = true;
        }
        break;
#endif
    }
    case 11:
#if defined(OK_3DS) || defined(OK_VITA)
        break;
#else
        if (input.confirmPressed) {
            platform_->setFullscreen(!platform_->isFullscreen());
            changed = true;
        }
        break;
#endif
    default:
        if (input.confirmPressed) state_ = State::MainMenu;
        break;
    }

    if (changed) {
        applyAudioVolumes();
        saveSettings();
    }
    if (input.backPressed) state_ = State::MainMenu;
}

bool GameApp::startRace()
{
    // On 3DS audio is loaded one sound per frame; starting a race before it
    // finishes makes every remaining load stall the race (3-4 fps). Gate the
    // start on audio readiness so the race only begins once loading is done.
    if (!audioLoaded_) {
        lastError_ = "Loading audio...";
        return false;
    }
    if (!contentLoaded_ || content_.tracks().empty() || content_.karts().empty() ||
        content_.characters().size() < 2) {
        lastError_ = "Not enough content to start a race.";
        return false;
    }

    stopRace();
    race_ = std::unique_ptr<Race>(new Race());

    trackIndex_ = std::max(0, std::min(static_cast<int>(content_.tracks().size()) - 1, trackIndex_));
    const TrackDef& track = content_.tracks()[static_cast<size_t>(trackIndex_)];

    RaceConfig config;
    config.participants = participants_;
    config.laps = lapSetting_ > 0 ? lapSetting_ : track.laps;
    config.trackId = track.id;
    config.aiDifficulty = difficultyScale(difficultyIndex_);
    if (const CharacterDef* character = selectedCharacter()) {
        config.playerCharacterId = character->id;
    }
    config.rivalCharacterIds = enabledRivalIds_;

    std::string error;
    if (!race_->setup(content_, track, config, error)) {
        lastError_ = error;
        log::error(error);
        race_.reset();
        return false;
    }

    if (!buildTrackVisual(*renderer_, race_->track(), trackVisual_, error)) {
        lastError_ = error;
        log::error(error);
        race_.reset();
        return false;
    }

    // Bake the top-down Mode 7 map once per track. The margin keeps the verge
    // and nearby props in frame without baking the whole distant skyline.
    if (renderer_->supportsPseudo3D() && !race_->track().samples().empty()) {
        f32 minX = race_->track().samples().front().position.x;
        f32 maxX = minX;
        f32 minZ = race_->track().samples().front().position.z;
        f32 maxZ = minZ;
        for (const TrackSample& sample : race_->track().samples()) {
            minX = minf(minX, sample.position.x);
            maxX = maxf(maxX, sample.position.x);
            minZ = minf(minZ, sample.position.z);
            maxZ = maxf(maxZ, sample.position.z);
        }
        constexpr f32 kMargin = 45.0f;
        pseudoTrackMin_ = Vec3(minX - kMargin, 0.0f, minZ - kMargin);
        const Vec3 boundsSize(maxX - minX + kMargin * 2.0f, 0.0f,
                              maxZ - minZ + kMargin * 2.0f);
        pseudoTrackSize_ = maxf(boundsSize.x, boundsSize.z);
        if (!renderer_->bakeTrackMap(trackVisual_.mesh, pseudoTrackMin_, boundsSize, 1024)) {
            log::warn("pseudo-3D: track map bake failed");
        }
    }

    const std::vector<Racer>& racers = race_->racers();
    kartVisuals_.clear();
    characterVisuals_.clear();
    kartVisuals_.resize(racers.size());
    characterVisuals_.resize(racers.size());

    for (size_t i = 0; i < racers.size(); ++i) {
        const Racer& racer = racers[i];
        if (!racer.kart || !racer.character) continue;

        std::unique_ptr<KartVisual> kart(new KartVisual());
        if (!kart->init(*renderer_, *racer.kart, racer.character->color, error)) {
            log::error(error);
            kart.reset();
        }
        kartVisuals_[i] = std::move(kart);

        const Vec3 mount = (racer.kart->characterMount + racer.character->mountOffset) *
                           racer.kart->visualScale;
        std::unique_ptr<CharacterVisual> character(new CharacterVisual());
        if (!character->init(*renderer_, *racer.character, mount, error)) {
            log::error(error);
            character.reset();
        } else {
            character->setEmotion(racer.character->defaultEmotion);
        }
        characterVisuals_[i] = std::move(character);
    }

    // Pseudo-3D billboards use a tiny atlas baked once from each kart mesh.
    if (renderer_->supportsPseudo3D()) {
        for (std::unique_ptr<KartVisual>& kart : kartVisuals_) {
            if (kart) kart->bakeSpriteAtlas(*renderer_);
        }
    }

    paused_ = false;
    pauseIndex_ = 0;
    replayActive_ = false;
    replayTime_ = 0.0f;
    if (platform_) platform_->playMusic("race_theme");

    // Ghost replay: reset recording and load a previous ghost for this track.
    ghostRecording_.clear();
    // Reserve for a full race: laps * trackLength / (avgSpeed * dt).
    if (race_) {
        const Track& t = race_->track();
        const int laps = race_->config().laps > 0 ? race_->config().laps : 1;
        const f32 avgSpeed = 20.0f;
        const f32 dt = 1.0f / 60.0f;
        const size_t estimate = static_cast<size_t>(
            (static_cast<f32>(laps) * t.length() / (avgSpeed * dt)) + 128.0f);
        ghostRecording_.reserve(estimate);
        // The replay only keeps its rolling window, so it does not need a
        // whole-race reservation (a full body per sample would be megabytes).
        const size_t replayEstimate = static_cast<size_t>(kReplayWindowSeconds / dt) + 16;
        kartReplayRecording_.assign(race_->racers().size(), {});
        for (auto& v : kartReplayRecording_) v.reserve(replayEstimate);
    }
    ghostSamples_.clear();
    ghostSaved_ = false;
    hasGhost_ = false;
    if (ghostVisual_) {
        ghostVisual_->shutdown(*renderer_);
        ghostVisual_.reset();
    }
    if (ghostCharacter_) {
        ghostCharacter_->shutdown(*renderer_);
        ghostCharacter_.reset();
    }
    if (renderer_ && !content_.tracks().empty()) {
        const TrackDef& t = content_.tracks()[static_cast<size_t>(trackIndex_)];
        const std::string path = ghostPathForTrack(t.id);
        std::string text;
        if (fileio::readText(path, text)) {
            Json json;
            std::string err;
            if (Json::parse(text, json, err) && json.isArray()) {
                for (size_t i = 0; i < json.size(); ++i) {
                    const Json& s = json.at(i);
                    if (!s.isObject()) continue;
                    GhostSample sample;
                    sample.time = s.getNumber("t", 0.0f);
                    sample.position = Vec3(s.getNumber("x", 0.0f), s.getNumber("y", 0.0f), s.getNumber("z", 0.0f));
                    sample.yaw = s.getNumber("yaw", 0.0f);
                    ghostSamples_.push_back(sample);
                }
                if (!ghostSamples_.empty()) {
                    const CharacterDef* ch = selectedCharacter();
                    const KartDef* kart = ch ? content_.findKart(ch->kartId) : nullptr;
                    if (!kart && !content_.karts().empty()) kart = &content_.karts().front();
                    if (kart) {
                        ghostVisual_.reset(new KartVisual());
                        std::string e;
                        if (!ghostVisual_->init(*renderer_, *kart, Color(0.6f, 0.8f, 1.0f, 1.0f), e)) {
                            ghostVisual_.reset();
                        } else {
                            hasGhost_ = true;
                            // The replay needs a driver too: a bare kart on the
                            // grid reads as a kart that spawned without a
                            // character.
                            if (ch) {
                                const Vec3 mount =
                                    (kart->characterMount + ch->mountOffset) * kart->visualScale;
                                ghostCharacter_.reset(new CharacterVisual());
                                if (!ghostCharacter_->init(*renderer_, *ch, mount, e)) {
                                    ghostCharacter_.reset();
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    raceUiTime_ = 0.0f;
    goTimer_ = 0.0f;
    lastDriftTier_ = 0;
    wasDrifting_ = false;
    itemPressBuffer_ = 0.0f;
    smokeTimer_ = 0.0f;
    flameTimer_ = 0.0f;
    cameraShake_ = 0.0f;
    lookBehindBlend_ = 0.0f;
    particles_.clear();
    skidMarks_.clear();
    kartAudio_.reset();
    state_ = State::Race;
    updateCamera(0.0f, true);
    log::info("race started: " + race_->config().trackId + ", " +
              std::to_string(racers.size()) + " racers, " + std::to_string(lapSetting_) + " laps");
    return true;
}

void GameApp::stopRace()
{
    if (renderer_) {
        for (auto& visual : characterVisuals_) {
            if (visual) visual->shutdown(*renderer_);
        }
        for (auto& visual : kartVisuals_) {
            if (visual) visual->shutdown(*renderer_);
        }
        if (trackVisual_.mesh != kInvalidMesh) {
            renderer_->destroyMesh(trackVisual_.mesh);
        }
    }
    characterVisuals_.clear();
    kartVisuals_.clear();
    trackVisual_ = TrackVisual();
    race_.reset();
    if (ghostVisual_) { ghostVisual_->shutdown(*renderer_); ghostVisual_.reset(); }
    if (ghostCharacter_) { ghostCharacter_->shutdown(*renderer_); ghostCharacter_.reset(); }
    hasGhost_ = false;
    replayActive_ = false;
    if (platform_) platform_->stopMusic();
    kartAudio_.reset();
}

void GameApp::updateRace(f32 dt)
{
    const InputState& input = platform_->input();

    if (input.pausePressed) {
        if (paused_) {
            paused_ = false;
        } else {
            paused_ = true;
            pauseIndex_ = 0;
        }
    }

    if (paused_) {
        if (input.upPressed) pauseIndex_ = (pauseIndex_ + 2) % 3;
        if (input.downPressed) pauseIndex_ = (pauseIndex_ + 1) % 3;
        if (input.confirmPressed) {
            if (pauseIndex_ == 0) {
                paused_ = false;
            } else if (pauseIndex_ == 1) {
                startRace();
            } else {
                stopRace();
                state_ = State::MainMenu;
            }
        }
        // Escape is bound to both Pause and Back, so ignore the back edge on
        // the same frame as a pause press or the menu closes immediately.
        if (input.backPressed && !input.pausePressed) paused_ = false;
        updateCamera(0.0f, false);
        return;
    }

    if (!race_) {
        state_ = State::MainMenu;
        return;
    }

    if (input.restartPressed) {
        startRace();
        return;
    }

    raceUiTime_ += dt;
    if (race_->state() == RaceState::Racing && race_->raceTime() < 1.2f) {
        goTimer_ += dt;
    }

    // Track how long the use-item button has been held continuously. A hold of
    // 1.0 s or more launches a projectile-type item backwards; a shorter hold
    // (or a tap) launches it forward. The launch is delayed until either the
    // button has been held for 1.0 s or it is released, so the direction can be
    // decided before the item is consumed.
    const bool releasedThisFrame = itemWasHeld_ && !input.useItemHeld;
    if (input.useItemHeld) itemHoldTime_ += dt;
    itemWasHeld_ = input.useItemHeld;

    const ItemDef* heldBefore = race_->playerHeldItem();
    if (!heldBefore) {
        itemHoldTime_ = 0.0f;
        itemHoldFired_ = false;
    } else if (!hadItem_) {
        // item just became available: restart the hold timer from now
        itemHoldTime_ = 0.0f;
        itemHoldFired_ = false;
    }
    hadItem_ = (heldBefore != nullptr);

    bool triggerUse = false;
    bool triggerBackwards = false;
    if (heldBefore && !itemHoldFired_) {
        if (input.useItemHeld && itemHoldTime_ >= kItemHoldBackwardsSeconds) {
            triggerUse = true;
            triggerBackwards = true;
            itemHoldFired_ = true;
        } else if (releasedThisFrame) {
            triggerUse = true;
            triggerBackwards = (itemHoldTime_ >= kItemHoldBackwardsSeconds);
            itemHoldFired_ = true;
        }
    }

    // Buffer item presses briefly so a press is never lost between pickup,
    // fixed simulation steps or a one-frame input edge.
    if (input.useItem) itemPressBuffer_ = kItemPressBufferSeconds;
    itemPressBuffer_ = maxf(0.0f, itemPressBuffer_ - dt);

    KartInput kartInput;
    kartInput.steering = input.steering;
    kartInput.throttle = input.throttle;
    kartInput.brake = input.brake;
    kartInput.drift = input.drift;
    kartInput.driftPressed = input.driftPressed;
    kartInput.useItem = triggerUse || (itemPressBuffer_ > 0.0f && heldBefore);
    kartInput.useItemHeld = input.useItemHeld;
    kartInput.useItemBackwards = triggerBackwards || (itemPressBuffer_ > 0.0f && heldBefore && itemHoldTime_ >= 1.0f);

    const ItemDef* itemBefore = race_->playerHeldItem();
    race_->update(dt, kartInput);
    // Save the ghost as soon as the player finishes: waiting for the results
    // screen could skip the save entirely (and append stopped samples).
    if (race_->playerFinished() && !ghostSaved_) {
        ghostSaved_ = true;
        saveGhost();
    }
    if (itemBefore && !race_->playerHeldItem()) {
        itemPressBuffer_ = 0.0f;
        itemHoldTime_ = 0.0f;
        itemHoldFired_ = false;
    }

    // Record ghost samples for the player.
    if (race_) {
        const std::vector<Racer>& racers = race_->racers();
        if (!racers.empty()) {
            const Racer& player = racers[static_cast<size_t>(race_->playerIndex())];
            const KartBody& body = player.controller.body();
            GhostSample sample;
            sample.time = race_->raceTime();
            sample.position = body.position;
            sample.yaw = body.yaw;
            ghostRecording_.push_back(sample);
        }
        // Record per-kart samples so the replay can animate the whole field,
        // not just the player. The full body is kept: drift, boost and surface
        // are what let the replay draw its effects and drive the audio mix.
        if (kartReplayRecording_.size() != racers.size())
            kartReplayRecording_.assign(racers.size(), {});
        const f32 now = race_->raceTime();
        for (size_t i = 0; i < racers.size(); ++i) {
            ReplaySample s;
            s.time = now;
            s.body = racers[i].controller.body();
            kartReplayRecording_[i].push_back(s);
        }
        // Keep a rolling window of the last few seconds to bound memory.
        const f32 cutoff = now - kReplayWindowSeconds;
        for (auto& v : kartReplayRecording_) {
            while (!v.empty() && v.front().time < cutoff) v.erase(v.begin());
        }
    }

    // One copy of the kart bodies feeds the tyre marks and the continuous
    // effects; the replay reuses the same code with its recorded bodies.
    effectBodies_.clear();
    effectBodies_.reserve(race_->racers().size());
    for (const Racer& racer : race_->racers()) effectBodies_.push_back(racer.controller.body());

    particles_.update(dt);

    // Tyre marks: both rear wheels of every kart leave rubber while the tyres
    // slide. Airborne or stationary karts break the trail instead of drawing a
    // line into the sky.
    skidMarks_.update(dt);
    trackSkidMarks(effectBodies_);

    emitRaceEffects(dt);
    updateCamera(dt, false);
    updateCharacterEmotions();

    if (race_->playerResultsReady() && !replayActive_) {
        replayActive_ = true;
        replayFinishTime_ = race_->raceTime();
        replayTime_ = std::max(0.0f, replayFinishTime_ - 5.0f);
        replayAngleIndex_ = 0;
        replayAngleTimer_ = 0.0f;
        // Crossfaded in the backend; the old hard stop cut the race theme.
        if (platform_) platform_->playMusic("results_theme");
        state_ = State::Results;
    }
}

void GameApp::updateCharacterEmotions()
{
    if (!race_) return;
    const std::vector<Racer>& racers = race_->racers();
    for (size_t i = 0; i < racers.size() && i < characterVisuals_.size(); ++i) {
        if (!characterVisuals_[i]) continue;
        const Racer& racer = racers[i];
        const KartBody& body = racer.controller.body();
        std::string emotion = "normal";
        if (racer.finished) {
            emotion = "happy";
        } else if (body.spinTimer > 0.0f) {
            emotion = "angry";
        } else if (body.boosting) {
            emotion = "excited";
        } else if (body.surface == SurfaceType::Grass) {
            emotion = "angry";
        } else if (racer.place == 1 && racer.isPlayer) {
            emotion = "happy";
        }
        if (characterVisuals_[i]->emotion() != emotion) {
            characterVisuals_[i]->setEmotion(emotion);
        }
    }
}

f32 GameApp::random01()
{
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return static_cast<f32>(rngState_ & 0xFFFFFFu) / 16777216.0f;
}

void GameApp::shakeCamera(f32 amount)
{
    cameraShake_ = clampf(cameraShake_ + amount, 0.0f, 1.6f);
}

std::string GameApp::glyphHint(InputGlyph glyph) const
{
    return std::string("[") + inputGlyphLabel(platform_->inputDeviceKind(), glyph,
                                            platform_->inputPreset()) + "]";
}

KartBody GameApp::visualBody(const Racer& racer) const
{
    KartBody body = racer.controller.body();
    if (!race_) return body;
    const KartBody& previous = racer.controller.previousBody();
    const f32 alpha = race_->renderAlpha();
    body.position = previous.position + (body.position - previous.position) * alpha;
    body.yaw = lerpAngle(previous.yaw, body.yaw, alpha);
    body.wheelSpin = lerpf(previous.wheelSpin, body.wheelSpin, alpha);
    body.steerVisual = lerpf(previous.steerVisual, body.steerVisual, alpha);
    body.bodyLean = lerpf(previous.bodyLean, body.bodyLean, alpha);
    body.bodyPitch = lerpf(previous.bodyPitch, body.bodyPitch, alpha);
    return body;
}

void GameApp::updateCamera(f32 dt, bool snap)
{
    if (!race_) return;
    const std::vector<Racer>& racers = race_->racers();
    if (racers.empty()) return;
    const Racer& player = racers[static_cast<size_t>(race_->playerIndex())];
    // The kart mesh is drawn interpolated between fixed steps. The camera and
    // sprite anchors must use the same sample, or they visibly lag/jitter
    // against the kart at render rates other than 60 Hz.
    const KartBody body = snap ? player.controller.body() : visualBody(player);

    const f32 maxSpeed = maxf(8.0f, player.physics.maxSpeed);
    const f32 speed = std::fabs(body.forwardSpeed);
    const f32 speedRatio = clampf(speed / maxSpeed, 0.0f, 1.2f);

    const bool lookingBehind = platform_->input().lookBehind && state_ == State::Race;
    const f32 blendTarget = lookingBehind ? 1.0f : 0.0f;
    lookBehindBlend_ =
        snap ? blendTarget
             : lerpf(lookBehindBlend_, blendTarget, 1.0f - std::exp(-7.0f * maxf(dt, 0.0f)));

    if (snap) {
        cameraFocus_ = body.position;
        cameraYaw_ = body.yaw;
        cameraFov_ = 57.0f;
        cameraBank_ = 0.0f;
    } else {
        // Track the kart, but ignore most of the hop bob: the old camera was
        // glued to body.position and therefore bounced and jittered.
        // Ignore almost all vertical hop bob: the chassis barely moves, and
        // following it made the frame jitter on every small bump.
        const Vec3 focusTarget(body.position.x, body.position.y * 0.10f, body.position.z);
        cameraFocus_ = lerp(cameraFocus_, focusTarget, 1.0f - std::exp(-12.0f * dt));
        cameraYaw_ = lerpAngle(cameraYaw_, body.yaw, 1.0f - std::exp(-5.0f * dt));
    }

    const f32 camYaw = cameraYaw_ + lookBehindBlend_ * PI;
    const Vec3 camForward(std::sin(camYaw), 0.0f, std::cos(camYaw));
    const Vec3 camRight(std::cos(camYaw), 0.0f, -std::sin(camYaw));

    // A small lateral offset that follows the steering input gives cornering a
    // sense of weight; it is smoothed so it cannot shake the frame.
            const f32 bankTarget = -clampf(body.steerSmooth, -1.0f, 1.0f) * 0.40f;
    cameraBank_ = snap ? bankTarget : lerpf(cameraBank_, bankTarget, 1.0f - std::exp(-4.5f * dt));

    const f32 distance =
        cameraDistance_ + speedRatio * 1.1f + (body.boosting ? 0.7f : 0.0f) + lookBehindBlend_ * 1.4f;
    const Vec3 focus = cameraFocus_ + Vec3(0.0f, 0.85f, 0.0f);
    // Height and look-ahead scale with the follow distance. A close camera that
    // kept the old 3.35 m height looked straight down at the kart and hid the
    // road; scaling them keeps the same framing at 5 m as at 11 m.
    const f32 eyeHeight = 1.05f + distance * 0.21f + speedRatio * 0.22f;
    const Vec3 desiredEye = focus - camForward * distance +
                            Vec3(0.0f, eyeHeight, 0.0f) + camRight * cameraBank_;
    const Vec3 desiredTarget =
        focus + camForward * (2.6f + distance * 0.34f + speedRatio * 2.0f) +
        Vec3(0.0f, 0.95f, 0.0f);

    if (snap) {
        camera_.eye = desiredEye;
        camera_.target = desiredTarget;
    } else {
        camera_.eye = lerp(camera_.eye, desiredEye, 1.0f - std::exp(-8.0f * dt));
        camera_.target = lerp(camera_.target, desiredTarget, 1.0f - std::exp(-11.0f * dt));
    }

    if (cameraShake_ > 0.001f && dt > 0.0f) {
        const f32 t = raceUiTime_;
        const f32 amp = cameraShake_;
        camera_.eye += Vec3(std::sin(t * 54.0f) * 0.16f * amp,
                            std::sin(t * 71.0f) * 0.11f * amp,
                            std::cos(t * 63.0f) * 0.16f * amp);
        cameraShake_ = maxf(0.0f, cameraShake_ - dt * 2.4f);
    }

    camera_.lookAt(camera_.eye, camera_.target);
    const f32 aspect = renderer_->height() > 0
                           ? static_cast<f32>(renderer_->width()) /
                                 static_cast<f32>(renderer_->height())
                           : 1.7778f;
    // Punch decay happens here, once per frame, so the kick is independent of
    // how the event was raised.
    const f32 punchDt = maxf(dt, 0.0f);
    boostFovPunch_ = maxf(0.0f, boostFovPunch_ - punchDt * 3.4f);
    hitFovPunch_ = maxf(0.0f, hitFovPunch_ - punchDt * 2.4f);
    const f32 targetFov =
        57.0f + speedRatio * 4.0f + (body.boosting ? 4.0f : 0.0f) +
        (body.drifting ? 1.5f : 0.0f) + lookBehindBlend_ * 3.0f +
        boostFovPunch_ * 5.0f + hitFovPunch_ * 3.0f;
    cameraFov_ = snap ? targetFov : lerpf(cameraFov_, targetFov, 1.0f - std::exp(-4.0f * dt));
    camera_.setPerspective(deg2rad(cameraFov_), aspect, 0.2f, 500.0f);
    renderer_->setCamera(camera_.view, camera_.projection, camera_.eye);

    for (size_t i = 0; i < racers.size() && i < characterVisuals_.size(); ++i) {
        if (!characterVisuals_[i]) continue;
        const Racer& racer = racers[i];
        const KartBody racerBody = visualBody(racer);
        characterVisuals_[i]->update(racerBody.position, racerBody.yaw, camera_.eye);
    }
}

void GameApp::updateReplayCamera(f32 dt)
{
    if (!replayActive_ || ghostRecording_.empty()) {
        replayActive_ = false;
        return;
    }

    const f32 previousReplayTime = replayTime_;
    replayTime_ += dt;
    replayAngleTimer_ += dt;
    if (replayAngleTimer_ >= 4.0f) {
        replayAngleTimer_ = 0.0f;
        replayAngleIndex_ = (replayAngleIndex_ + 1) % 4;
        if (replayAngleIndex_ == 0) {
            replayTime_ = std::max(0.0f, replayFinishTime_ - 5.0f);
        }
    }
    if (replayTime_ > replayFinishTime_) {
        replayTime_ = std::max(0.0f, replayFinishTime_ - 5.0f);
        replayAngleIndex_ = (replayAngleIndex_ + 1) % 4;
        replayAngleTimer_ = 0.0f;
        if (replayAngleIndex_ == 0) replayActive_ = false;
        if (!replayActive_) return;
    }

    if (replayTime_ < previousReplayTime) {
        // The replay looped back to its start: drop the trails so nothing is
        // drawn straight across the jump.
        particles_.clear();
        skidMarks_.clear();
    }

    // Sample ghost recording at replayTime_ (binary search, O(log n)).
    auto rit = std::lower_bound(ghostRecording_.begin(), ghostRecording_.end(), replayTime_,
                                [](const GhostSample& s, f32 v) { return s.time < v; });
    size_t idx = (rit == ghostRecording_.begin()) ? 0 : static_cast<size_t>(rit - ghostRecording_.begin()) - 1;
    if (idx + 1 >= ghostRecording_.size() && ghostRecording_.size() > 1)
        idx = ghostRecording_.size() - 2;
    if (idx + 1 < ghostRecording_.size()) {
        const GhostSample& a = ghostRecording_[idx];
        const GhostSample& b = ghostRecording_[idx + 1];
        const f32 span = b.time - a.time;
        const f32 frac = span > 0.0001f ? (replayTime_ - a.time) / span : 0.0f;
        const f32 f = clampf(frac, 0.0f, 1.0f);
        replayPosition_ = a.position + (b.position - a.position) * f;
        replayYaw_ = lerpAngle(a.yaw, b.yaw, f);
    } else if (!ghostRecording_.empty()) {
        replayPosition_ = ghostRecording_.back().position;
        replayYaw_ = ghostRecording_.back().yaw;
    }

    // Camera angle selection.
    f32 camYaw = replayYaw_;
    f32 height = 3.5f;
    f32 distance = 9.0f;
    switch (replayAngleIndex_) {
    case 0: camYaw = replayYaw_ + PI; height = 3.0f; distance = 10.0f; break; // chase behind
    case 1: camYaw = replayYaw_ - (PI * 0.5f); height = 4.5f; distance = 9.0f; break; // side
    case 2: camYaw = replayYaw_; height = 3.0f; distance = 10.0f; break; // front (look back)
    case 3: camYaw = replayYaw_ + (PI * 0.5f); height = 12.0f; distance = 6.0f; break; // high side
    default: break;
    }

    const Vec3 camForward(std::sin(camYaw), 0.0f, std::cos(camYaw));
    const Vec3 desiredEye = replayPosition_ - camForward * distance + Vec3(0.0f, height, 0.0f);
    const Vec3 desiredTarget = replayPosition_ + Vec3(0.0f, 1.2f, 0.0f);

    camera_.eye = lerp(camera_.eye, desiredEye, 0.12f);
    camera_.target = lerp(camera_.target, desiredTarget, 0.18f);
    camera_.lookAt(camera_.eye, camera_.target);
    const f32 aspect = renderer_->height() > 0
                           ? static_cast<f32>(renderer_->width()) /
                                 static_cast<f32>(renderer_->height())
                           : 1.7778f;
    camera_.setPerspective(deg2rad(60.0f), aspect, 0.2f, 500.0f);
    renderer_->setCamera(camera_.view, camera_.projection, camera_.eye);

    // Sample every recorded body (interpolated) for the whole field.
    if (!kartReplayRecording_.empty()) {
        if (replayBodies_.size() != kartReplayRecording_.size())
            replayBodies_.assign(kartReplayRecording_.size(), KartBody());
        for (size_t i = 0; i < kartReplayRecording_.size(); ++i) {
            const auto& rec = kartReplayRecording_[i];
            if (rec.empty()) continue;
            auto rit = std::lower_bound(rec.begin(), rec.end(), replayTime_,
                                        [](const ReplaySample& s, f32 v) { return s.time < v; });
            size_t idx = (rit == rec.begin()) ? 0 : static_cast<size_t>(rit - rec.begin()) - 1;
            if (idx + 1 >= rec.size() && rec.size() > 1) idx = rec.size() - 2;
            const ReplaySample* a = &rec[idx];
            const ReplaySample* b = (idx + 1 < rec.size()) ? &rec[idx + 1] : a;
            f32 f = 0.0f;
            if (b != a) {
                const f32 span = b->time - a->time;
                const f32 frac = span > 0.0001f ? (replayTime_ - a->time) / span : 0.0f;
                f = clampf(frac, 0.0f, 1.0f);
            }
            // Discrete state (drifting, boost tier, surface) comes from the
            // nearer sample; numbers that move every frame are interpolated so
            // the replay never steps.
            KartBody bodyOut = f < 0.5f ? a->body : b->body;
            bodyOut.position = a->body.position + (b->body.position - a->body.position) * f;
            bodyOut.yaw = lerpAngle(a->body.yaw, b->body.yaw, f);
            bodyOut.forwardSpeed = lerpf(a->body.forwardSpeed, b->body.forwardSpeed, f);
            bodyOut.lateralSpeed = lerpf(a->body.lateralSpeed, b->body.lateralSpeed, f);
            bodyOut.driftAngle = lerpf(a->body.driftAngle, b->body.driftAngle, f);
            bodyOut.driftCharge = lerpf(a->body.driftCharge, b->body.driftCharge, f);
            bodyOut.steerVisual = lerpf(a->body.steerVisual, b->body.steerVisual, f);
            bodyOut.bodyLean = lerpf(a->body.bodyLean, b->body.bodyLean, f);
            bodyOut.bodyPitch = lerpf(a->body.bodyPitch, b->body.bodyPitch, f);
            bodyOut.wheelSpin = lerpf(a->body.wheelSpin, b->body.wheelSpin, f);
            bodyOut.verticalVelocity = lerpf(a->body.verticalVelocity, b->body.verticalVelocity, f);
            bodyOut.boostTimer = lerpf(a->body.boostTimer, b->body.boostTimer, f);
            replayBodies_[i] = bodyOut;
        }
    }
}

void GameApp::applyAudioVolumes()
{
    audioMix_.applyUserVolumes(masterVolume_, musicVolume_, sfxVolume_, engineVolume_);
    kartAudio_.setMix(audioMix_);
}

void GameApp::emitRaceEffects(f32 dt)
{
    if (!race_) return;
    const std::vector<Racer>& racers = race_->racers();
    if (racers.empty()) return;
    const int playerIndex = race_->playerIndex();

    for (const RaceEvent& event : race_->events()) {
        switch (event.kind) {
        case RaceEventKind::Boost:
            // The boost reads through the engine and the wind loop (both are
            // speed driven), plus a short FOV punch so the release is felt.
            if (event.racer == playerIndex) {
                shakeCamera(0.30f);
                boostFovPunch_ = 1.0f;
            }
            for (int i = 0; i < 8; ++i) {
                Particle p;
                p.position = event.position + Vec3((random01() - 0.5f) * 0.8f,
                                                   0.3f + random01() * 0.4f,
                                                   (random01() - 0.5f) * 0.8f);
                p.velocity = Vec3((random01() - 0.5f) * 3.0f, 1.0f + random01() * 2.0f,
                                  (random01() - 0.5f) * 3.0f);
                p.maxLife = p.life = 0.25f + random01() * 0.2f;
                p.size = 0.35f + random01() * 0.3f;
                p.growth = 1.2f;
                p.color = Color(1.0f, 0.78f, 0.28f, 0.9f);
                p.additive = true;
                particles_.emit(p);
            }
            break;
        case RaceEventKind::Landing: {
            const int count = event.magnitude > 3.0f ? 8 : 4;
            for (int i = 0; i < count; ++i) {
                const f32 angle = random01() * TAU;
                Particle p;
                p.position = event.position +
                             Vec3(std::cos(angle) * 0.5f, 0.12f, std::sin(angle) * 0.5f);
                p.velocity = Vec3(std::cos(angle) * (1.5f + random01() * 2.0f),
                                  0.4f + random01() * 0.7f,
                                  std::sin(angle) * (1.5f + random01() * 2.0f));
                p.maxLife = p.life = 0.35f + random01() * 0.3f;
                p.size = 0.3f + random01() * 0.3f;
                p.growth = 1.4f;
                p.drag = 0.25f;
                p.gravity = 3.0f;
                p.color = Color(0.78f, 0.74f, 0.66f, 0.55f);
                particles_.emit(p);
            }
            if (event.racer == playerIndex) shakeCamera(0.30f);
            break;
        }
        case RaceEventKind::WallHit: {
            const f32 strength = clampf(event.magnitude / 18.0f, 0.15f, 1.0f);
            if (event.racer == playerIndex) {
                shakeCamera(0.55f * strength);
                kartAudio_.impact(strength);
            }
            const int count = 3 + static_cast<int>(strength * 5.0f);
            for (int i = 0; i < count; ++i) {
                Particle p;
                p.position = event.position + Vec3(0.0f, 0.45f, 0.0f);
                p.velocity = Vec3((random01() - 0.5f) * 7.0f, 1.5f + random01() * 3.0f,
                                  (random01() - 0.5f) * 7.0f);
                p.maxLife = p.life = 0.18f + random01() * 0.2f;
                p.size = 0.16f + random01() * 0.12f;
                p.gravity = 14.0f;
                p.color = Color(1.0f, 0.85f, 0.35f, 1.0f);
                p.additive = true;
                particles_.emit(p);
            }
            break;
        }
        case RaceEventKind::KartBump: {
            if (event.racer == playerIndex) {
                shakeCamera(0.18f);
                kartAudio_.bump(clampf(event.magnitude / 10.0f, 0.25f, 1.0f));
            }
            for (int i = 0; i < 3; ++i) {
                Particle p;
                p.position = event.position;
                p.velocity = Vec3((random01() - 0.5f) * 5.0f, 1.0f + random01() * 2.0f,
                                  (random01() - 0.5f) * 5.0f);
                p.maxLife = p.life = 0.16f + random01() * 0.15f;
                p.size = 0.14f + random01() * 0.1f;
                p.gravity = 12.0f;
                p.color = Color(1.0f, 0.92f, 0.6f, 0.9f);
                p.additive = true;
                particles_.emit(p);
            }
            break;
        }
        case RaceEventKind::SpinOut: {
            if (event.racer == playerIndex) {
                shakeCamera(0.7f);
                hitFovPunch_ = 1.0f;
                kartAudio_.impact(0.9f);
            }
            for (int i = 0; i < 16; ++i) {
                Particle p;
                p.position = event.position;
                p.velocity = Vec3((random01() - 0.5f) * 8.0f, 1.0f + random01() * 3.0f,
                                  (random01() - 0.5f) * 8.0f);
                p.maxLife = p.life = 0.35f + random01() * 0.3f;
                p.size = 0.22f + random01() * 0.18f;
                p.color = Color(0.95f, 0.62f, 0.25f, 0.95f);
                p.additive = true;
                particles_.emit(p);
            }
            break;
        }
        case RaceEventKind::ItemHit: {
            if (event.racer == playerIndex) {
                shakeCamera(0.55f);
                hitFovPunch_ = 1.0f;
                kartAudio_.impact(0.55f);
            }
            for (int i = 0; i < 10; ++i) {
                Particle p;
                p.position = event.position;
                p.velocity = Vec3((random01() - 0.5f) * 6.0f, 1.0f + random01() * 3.0f,
                                  (random01() - 0.5f) * 6.0f);
                p.maxLife = p.life = 0.25f + random01() * 0.25f;
                p.size = 0.2f + random01() * 0.16f;
                p.color = Color(0.55f, 0.80f, 1.0f, 0.9f);
                p.additive = true;
                particles_.emit(p);
            }
            break;
        }
        }
    }
    race_->clearEvents();

    // The continuous half runs off a plain body list so the results replay can
    // reuse it with its recorded bodies.
    emitDrivingEffects(dt, effectBodies_, playerIndex, false);
}

void GameApp::trackSkidMarks(const std::vector<KartBody>& bodies)
{
    // Both rear wheels of every kart leave rubber while the tyres slide.
    // Airborne or stationary karts break the trail instead of drawing a line
    // into the sky.
    for (size_t i = 0; i < bodies.size(); ++i) {
        const KartBody& body = bodies[i];
        const bool sliding = body.drifting && !body.airborne &&
                             std::fabs(body.forwardSpeed) > 6.0f;
        const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
        const Vec3 right(std::cos(body.yaw), 0.0f, -std::sin(body.yaw));
        for (int side = -1; side <= 1; side += 2) {
            const Vec3 wheel = body.position - forward * 0.78f +
                               right * (static_cast<f32>(side) * 0.62f);
            skidMarks_.trackWheel(static_cast<int>(i) * 2 + (side > 0 ? 1 : 0), wheel, sliding);
        }
    }
}

void GameApp::updateReplayEffects(f32 dt)
{
    if (!race_ || replayBodies_.empty()) return;
    emitDrivingEffects(dt, replayBodies_, race_->playerIndex(), true);
}

void GameApp::emitDrivingEffects(f32 dt, const std::vector<KartBody>& bodies, int playerIndex,
                                 bool replay)
{
    if (bodies.empty()) return;
    if (playerIndex < 0 || playerIndex >= static_cast<int>(bodies.size())) return;

    auto emitDriftSmoke = [&](const KartBody& body, bool forced) {
        if (!body.drifting || body.airborne || std::fabs(body.forwardSpeed) < 7.0f) return;
        if (!forced && random01() > 0.45f) return;
        const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
        const Vec3 right(std::cos(body.yaw), 0.0f, -std::sin(body.yaw));
        for (int side = -1; side <= 1; side += 2) {
            Particle p;
            p.position = body.position - forward * 0.85f +
                         right * (static_cast<f32>(side) * 0.72f) + Vec3(0.0f, 0.12f, 0.0f);
            p.velocity = -forward * (1.4f + random01()) +
                         right * ((random01() - 0.5f) * 1.2f) +
                         Vec3(0.0f, 0.5f + random01() * 0.7f, 0.0f);
            p.maxLife = p.life = 0.45f + random01() * 0.3f;
            p.size = 0.28f + random01() * 0.24f;
            p.growth = 1.25f;
            p.drag = 0.4f;
            if (body.driftTier >= 3) p.color = Color(0.95f, 0.45f, 0.95f, 0.55f);
            else if (body.driftTier == 2) p.color = Color(1.0f, 0.65f, 0.20f, 0.55f);
            else if (body.driftTier == 1) p.color = Color(0.40f, 0.70f, 1.0f, 0.50f);
            else p.color = Color(0.85f, 0.87f, 0.92f, 0.40f);
            particles_.emit(p);
        }
    };

    const KartBody& playerBody = bodies[static_cast<size_t>(playerIndex)];
    smokeTimer_ += dt;
    flameTimer_ += dt;

    if (smokeTimer_ >= 0.03f) {
        smokeTimer_ = 0.0f;
        emitDriftSmoke(playerBody, true);

        // Mini-turbo charge sparks at the rear wheels. Blue, orange and
        // pink/purple communicate the three levels at a glance.
        if (playerBody.drifting && !playerBody.airborne && playerBody.driftTier > 0) {
            const Color sparkColor = playerBody.driftTier >= 3 ? Color(0.95f, 0.45f, 0.95f)
                                     : playerBody.driftTier == 2 ? Color(1.0f, 0.65f, 0.20f)
                                                                : Color(0.40f, 0.70f, 1.0f);
            const Vec3 forward(std::sin(playerBody.yaw), 0.0f, std::cos(playerBody.yaw));
            const Vec3 right(std::cos(playerBody.yaw), 0.0f, -std::sin(playerBody.yaw));
            for (int side = -1; side <= 1; side += 2) {
                Particle p;
                p.position = playerBody.position - forward * 0.9f +
                             right * (static_cast<f32>(side) * 0.72f) + Vec3(0.0f, 0.20f, 0.0f);
                p.velocity = -forward * (1.0f + random01() * 1.5f) +
                             right * (static_cast<f32>(side) * (0.6f + random01())) +
                             Vec3(0.0f, 0.8f + random01() * 1.2f, 0.0f);
                p.maxLife = p.life = 0.12f + random01() * 0.08f;
                p.size = 0.07f + random01() * 0.05f;
                p.gravity = 6.0f;
                p.color = sparkColor;
                p.additive = true;
                particles_.emit(p);
            }
        }

        // One cue per charge stage. The synthetic turbo blip is gone: the cue
        // is a recorded gear click raised a step per tier.
        if (playerBody.drifting && playerBody.driftTier != lastDriftTier_ &&
            playerBody.driftTier > 0) {
            lastDriftTier_ = playerBody.driftTier;
            kartAudio_.chargeStage(playerBody.driftTier);
        }
        // Tyre scrub is a continuous loop driven by actual slip now, so a
        // drift no longer fires a screech on a fixed beat. Only the start
        // keeps a small camera kick.
        if (!playerBody.drifting) lastDriftTier_ = 0;
        // Shake belongs to the chase camera; the replay owns its own framing.
        if (!replay && playerBody.drifting && !wasDrifting_) {
            shakeCamera(0.14f);
            kartAudio_.driftStart();
        }
        wasDrifting_ = playerBody.drifting;
        if (!playerBody.airborne && std::fabs(playerBody.forwardSpeed) > 5.0f &&
            (playerBody.surface == SurfaceType::Grass ||
             playerBody.surface == SurfaceType::Dirt)) {
            const Vec3 forward(std::sin(playerBody.yaw), 0.0f, std::cos(playerBody.yaw));
            Particle p;
            p.position = playerBody.position - forward * 0.9f + Vec3(0.0f, 0.1f, 0.0f);
            p.velocity = -forward * 1.5f + Vec3((random01() - 0.5f) * 1.2f, 0.6f, (random01() - 0.5f) * 1.2f);
            p.maxLife = p.life = 0.4f;
            p.size = 0.3f;
            p.growth = 1.2f;
            p.color = playerBody.surface == SurfaceType::Dirt
                          ? Color(0.55f, 0.44f, 0.30f, 0.5f)
                          : Color(0.42f, 0.48f, 0.32f, 0.5f);
            particles_.emit(p);
        }
    }

    // Rival karts get lighter effects, only when close enough to be seen.
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (static_cast<int>(i) == playerIndex) continue;
        const KartBody& body = bodies[i];
        if (lengthSq(body.position - playerBody.position) > 70.0f * 70.0f) continue;
        emitDriftSmoke(body, false);
    }

    if (flameTimer_ >= 0.02f) {
        flameTimer_ = 0.0f;
        auto emitFlames = [&](const KartBody& body) {
            if (!body.boosting) return;
            const Vec3 forward(std::sin(body.yaw), 0.0f, std::cos(body.yaw));
            Particle p;
            p.position = body.position - forward * 1.15f + Vec3(0.0f, 0.42f, 0.0f) +
                         Vec3((random01() - 0.5f) * 0.3f, 0.0f, (random01() - 0.5f) * 0.3f);
            const f32 kick = body.boostTier >= 3 ? 7.0f : body.boostTier == 2 ? 5.5f : 4.5f;
            p.velocity = -forward * kick +
                         Vec3((random01() - 0.5f) * 0.8f, 0.4f, (random01() - 0.5f) * 0.8f);
            p.maxLife = p.life = 0.18f + random01() * 0.10f;
            p.size = 0.30f + random01() * 0.18f;
            p.growth = 1.6f;
            p.drag = 0.4f;
            p.color = Color(1.0f, 0.60f + 0.2f * random01(), 0.20f, 0.95f);
            p.additive = true;
            particles_.emit(p);
        };
        emitFlames(playerBody);
        for (size_t i = 0; i < bodies.size(); ++i) {
            if (static_cast<int>(i) == playerIndex) continue;
            const KartBody& body = bodies[i];
            if (lengthSq(body.position - playerBody.position) > 55.0f * 55.0f) continue;
            emitFlames(body);
        }
    }
}

void GameApp::loadSettings()
{
    std::string text;
    if (!fileio::readText("settings.json", text)) return;
    Json json;
    std::string error;
    if (!Json::parse(text, json, error)) return;
    if (!json.isObject()) return;
    showOverlay_ = json.getBool("overlay", showOverlay_);
    sunShadows_ = json.getBool("sunShadows", sunShadows_);
    pseudo3D_ = json.getBool("pseudo3D", pseudo3D_);
    masterVolume_ = clampf(json.getNumber("masterVolume", masterVolume_), 0.0f, 1.0f);
    musicVolume_ = clampf(json.getNumber("musicVolume", musicVolume_), 0.0f, 1.0f);
    sfxVolume_ = clampf(json.getNumber("sfxVolume", sfxVolume_), 0.0f, 1.0f);
    engineVolume_ = clampf(json.getNumber("engineVolume", engineVolume_), 0.0f, 1.0f);
    // Clamp on load too: an older settings file may hold the old 11 m distance.
    cameraDistance_ = clampf(json.getNumber("cameraDistance", cameraDistance_), 3.0f, 9.0f);
    lapSetting_ = json.getInt("laps", lapSetting_);
    if (lapSetting_ < 1) lapSetting_ = 1;
    if (lapSetting_ > 9) lapSetting_ = 9;
    resolutionIndex_ = json.getInt("resolutionIndex", resolutionIndex_);
    if (resolutionIndex_ < 0 || resolutionIndex_ > 3) resolutionIndex_ = 0;
#if !defined(OK_3DS) && !defined(OK_VITA)
    if (platform_ && renderer_) {
        static const int kRes[][2] = {{1280,720},{1600,900},{1920,1080},{2560,1440}};
        platform_->setWindowSize(kRes[resolutionIndex_][0], kRes[resolutionIndex_][1]);
        renderer_->resize(kRes[resolutionIndex_][0], kRes[resolutionIndex_][1]);
    }
#endif
    if (platform_) {
        const int presetInt = json.getInt("inputPreset", static_cast<int>(platform_->inputPreset()));
        platform_->setInputPreset(presetInt == 1 ? InputPreset::Triggers : InputPreset::MarioKart);
#ifndef OK_3DS
        if (json.getBool("fullscreen", platform_->isFullscreen())) {
            platform_->setFullscreen(true);
        } else {
            platform_->setFullscreen(false);
        }
#endif
    }
}

void GameApp::saveSettings()
{
    char buffer[2048];
    const int n = std::snprintf(buffer, sizeof(buffer),
                  "{\"overlay\":%s,\"sunShadows\":%s,\"pseudo3D\":%s,\"cameraDistance\":%.2f,\"laps\":%d,"
                  "\"resolutionIndex\":%d,\"inputPreset\":%d,\"fullscreen\":%s,"
                  "\"masterVolume\":%.2f,\"musicVolume\":%.2f,\"sfxVolume\":%.2f,"
                  "\"engineVolume\":%.2f}",
                  showOverlay_ ? "true" : "false", sunShadows_ ? "true" : "false",
                  pseudo3D_ ? "true" : "false",
                  static_cast<double>(cameraDistance_), lapSetting_, resolutionIndex_,
                  platform_ && platform_->inputPreset() == InputPreset::Triggers ? 1 : 0,
                  platform_ && platform_->isFullscreen() ? "true" : "false",
                  static_cast<double>(masterVolume_), static_cast<double>(musicVolume_),
                  static_cast<double>(sfxVolume_), static_cast<double>(engineVolume_));
    if (n < 0) return;
    std::FILE* f = std::fopen("settings.json", "wb");
    if (f) {
        std::fwrite(buffer, 1, static_cast<size_t>(n), f);
        std::fclose(f);
    }
}

void GameApp::loadAudio()
{
    if (!platform_) return;
    // Walk the whole content tree: pack effects live several folders deep
    // (Packs/<id>/Sounds), and a fixed-depth scan silently missed every one of
    // them, which left drift, brake and item cues with no sample behind the id.
    int loaded = 0;
    loadAudioFilesInDir(*platform_, platform_->contentRoot(), loaded);
    log::info("audio: " + std::to_string(loaded) + " audio file(s) loaded");

    // The kart recording set keeps the sound designer's file names. Register
    // the semantic ids the game asks for on top of them, so gameplay never
    // depends on a file name (and a pack can override one by shipping
    // <id>.wav, which the walk above loads straight onto the same id).
    // Every id below is a recording. The synthesised brake, skid and drift
    // charge files were removed with the ids that played them.
    const std::string dir =
        fileio::join(platform_->contentRoot(), "Base/Sound/SFX/BasicKart");
    int aliased = 0;
    for (const SoundAlias& alias : kKartSoundAliases) {
        const std::string path = fileio::join(dir, alias.file);
        if (!fileio::exists(path)) continue;
        platform_->loadSound(alias.id, path);
        ++aliased;
    }
    log::info("audio: " + std::to_string(aliased) + " kart sound(s) aliased");
    audioLoaded_ = true;
}

void GameApp::queueAudioFor3DS()
{
#ifdef OK_3DS
    pendingAudio_.clear();
    audioLoadIndex_ = 0;
    const std::string dir =
        fileio::join(platform_->contentRoot(), "Base/Sound/SFX/BasicKart");
    for (const SoundAlias& alias : kKartSoundAliases) {
        const std::string path = fileio::join(dir, alias.file);
        if (fileio::exists(path)) pendingAudio_.emplace_back(alias.id, path);
    }
    queueOggsInDir(platform_->contentRoot(), pendingAudio_);
    log::info("audio: queued " + std::to_string(pendingAudio_.size()) +
              " sound(s) for frame-by-frame loading");
#endif
}

void GameApp::updateAudioLoading()
{
#ifdef OK_3DS
    if (audioLoaded_) return;
    if (audioLoadIndex_ >= pendingAudio_.size()) {
        pendingAudio_.clear();
        audioLoaded_ = true;
        log::info("audio: deferred loading complete");
        return;
    }
    const auto& entry = pendingAudio_[audioLoadIndex_++];
#ifdef OK_3DS
    // Decoding a full Ogg Vorbis track (stb_vorbis) in one frame blocks the 3DS
    // for several seconds and drops the frame rate to zero. Skip Ogg files on
    // 3DS so the game stays responsive; music is unavailable there until the
    // decoder learns to stream or run off the main thread.
    const std::string ext = fileio::extensionOf(entry.second);
    if (ext == "ogg" || ext == "OGG" || ext == "oga" || ext == "OGA") {
        log::info("audio: skipping Ogg on 3DS (" + entry.first + ")");
        return;
    }
#endif
    platform_->loadSound(entry.first, entry.second);
#else
    audioLoaded_ = true;
#endif
}

void GameApp::saveGhost()
{
    if (ghostRecording_.empty() || content_.tracks().empty()) return;
    const TrackDef& t = content_.tracks()[static_cast<size_t>(trackIndex_)];
    const std::string path = ghostPathForTrack(t.id);
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fputs("[", f);
    for (size_t i = 0; i < ghostRecording_.size(); ++i) {
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "%s{\"t\":%.3f,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"yaw\":%.3f}",
                      i == 0 ? "" : ",", static_cast<double>(ghostRecording_[i].time),
                      static_cast<double>(ghostRecording_[i].position.x),
                      static_cast<double>(ghostRecording_[i].position.y),
                      static_cast<double>(ghostRecording_[i].position.z),
                      static_cast<double>(ghostRecording_[i].yaw));
        std::fputs(buf, f);
    }
    std::fputs("]", f);
    std::fclose(f);
}

void GameApp::debugDumpCamera() const
{
    std::printf("CAMERA eye=(%.2f %.2f %.2f) target=(%.2f %.2f %.2f)\n",
                static_cast<double>(camera_.eye.x), static_cast<double>(camera_.eye.y),
                static_cast<double>(camera_.eye.z), static_cast<double>(camera_.target.x),
                static_cast<double>(camera_.target.y), static_cast<double>(camera_.target.z));
    if (!race_) return;
    const std::vector<Racer>& racers = race_->racers();
    const Mat4 viewProj = camera_.view * camera_.projection;
    for (size_t i = 0; i < racers.size(); ++i) {
        const KartBody& body = racers[i].controller.body();
        const Vec3 ndc = viewProj.transformPoint(body.position + Vec3(0, 0.4f, 0));
        const bool hasCharacter = i < characterVisuals_.size() && characterVisuals_[i];
        std::printf("  racer %u%s pos=(%.2f %.2f %.2f) ndc=(%.2f %.2f %.2f) yaw=%.2f "
                    "speed=%.2f kart=%s char=%s%s%s\n",
                    static_cast<unsigned>(i), racers[i].isPlayer ? " (player)" : "",
                    static_cast<double>(body.position.x), static_cast<double>(body.position.y),
                    static_cast<double>(body.position.z), static_cast<double>(ndc.x),
                    static_cast<double>(ndc.y), static_cast<double>(ndc.z),
                    static_cast<double>(body.yaw), static_cast<double>(body.forwardSpeed),
                    (i < kartVisuals_.size() && kartVisuals_[i]) ? "yes" : "no",
                    hasCharacter ? "yes" : "no",
                    racers[i].character ? " " : "",
                    racers[i].character ? racers[i].character->id.c_str() : "none");
    }
    std::printf("  ghost samples=%u visual=%s character=%s time=%.2f\n",
                static_cast<unsigned>(ghostSamples_.size()), ghostVisual_ ? "yes" : "no",
                ghostCharacter_ ? "yes" : "no", static_cast<double>(race_->raceTime()));
}

void GameApp::updateResults(f32 dt)
{
    const InputState& input = platform_->input();
    if (replayActive_) {
        const f32 frameDt = dt > 0.0f ? dt : (1.0f / 60.0f);
        updateReplayCamera(frameDt);
        if (replayActive_) {
            // The replay plays back a real recording, so it gets the same
            // particles, tyre marks and audio snapshot as the race did.
            particles_.update(frameDt);
            skidMarks_.update(frameDt);
            trackSkidMarks(replayBodies_);
            updateReplayEffects(frameDt);

            replayAudioStates_.clear();
            replayAudioStates_.reserve(replayBodies_.size());
            const std::vector<Racer>* racers = race_ ? &race_->racers() : nullptr;
            for (size_t i = 0; i < replayBodies_.size(); ++i) {
                const KartBody& body = replayBodies_[i];
                DriveState audioState;
                audioState.position = body.position;
                audioState.yaw = body.yaw;
                audioState.forwardSpeed = body.forwardSpeed;
                audioState.maxSpeed = (racers && i < racers->size())
                                          ? maxf(8.0f, (*racers)[i].physics.maxSpeed)
                                          : 20.0f;
                audioState.driftAngle = body.driftAngle;
                audioState.driftTier = body.driftTier;
                audioState.drifting = body.drifting;
                audioState.boosting = body.boosting;
                audioState.airborne = body.airborne;
                audioState.finished = racers && i < racers->size() && (*racers)[i].finished;
                audioState.surface = body.surface;
                audioState.spinTimer = body.spinTimer;
                replayAudioStates_.push_back(audioState);
            }
        }
        // Keep characters (including the replayed field) animated from the
        // recorded samples so no kart stays frozen during the replay.
        for (size_t i = 0; i < characterVisuals_.size() && i < replayBodies_.size(); ++i) {
            if (!characterVisuals_[i]) continue;
            characterVisuals_[i]->update(replayBodies_[i].position, replayBodies_[i].yaw,
                                         camera_.eye);
        }
        updateCharacterEmotions();
        // While the replay is running, confirm/back skips it to reveal the
        // leaderboard instead of leaving the results screen entirely.
        if (input.confirmPressed || input.backPressed) {
            replayActive_ = false;
        }
        if (input.restartPressed) {
            replayActive_ = false;
            startRace();
            return;
        }
        return;
    }
    if (input.confirmPressed || input.backPressed) {
        replayActive_ = false;
        stopRace();
        state_ = State::MainMenu;
    } else if (input.restartPressed) {
        replayActive_ = false;
        startRace();
    }
}

void GameApp::render()
{
    if (!renderer_ || !renderer_->isReady()) return;

    if (state_ == State::Race || state_ == State::Results) {
        renderRace();
        return;
    }

    renderer_->beginFrame(kBackground);
    ui_.begin(*renderer_, renderer_->width(), renderer_->height());
    switch (state_) {
    case State::MainMenu: renderMenu(); break;
    case State::CharacterSelect: renderCharacterSelect(); break;
    case State::Settings: renderSettings(); break;
    default: break;
    }
    if (showOverlay_) renderOverlay();
    ui_.end(*renderer_);
    renderer_->endFrame();
}

void GameApp::drawPanel(f32 x, f32 y, f32 w, f32 h, const Color& fill, const Color& borderColor)
{
    ui_.rect(x, y, w, h, fill);
    ui_.border(x, y, w, h, maxf(1.0f, uiScale()), borderColor);
}

void GameApp::renderMenu()
{
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());

    const f32 t = uiTime_;
    ui_.rect(0, 0, w, h * 0.42f, Color(0.10f, 0.16f, 0.28f));

    // Speed lines drifting across the header: cheap parallax that makes the
    // menu feel alive without any extra assets.
    for (int i = 0; i < 7; ++i) {
        const f32 speed = 34.0f + static_cast<f32>(i) * 19.0f;
        const f32 lineY = h * 0.055f + static_cast<f32>(i) * h * 0.048f;
        const f32 length =
            (70.0f + 80.0f * std::fmod(static_cast<f32>(i) * 0.41f, 1.0f)) * s;
        const f32 span = w + length * 2.0f;
        const f32 x = std::fmod(t * speed * s + static_cast<f32>(i) * 227.0f * s, span) - length;
        ui_.rect(x, lineY, length, 2.0f * s,
                 Color(0.60f, 0.78f, 1.0f, 0.06f + 0.045f * static_cast<f32>(i % 3)));
    }

    // A little kart keeps driving along the top edge.
    {
        const f32 kartSpan = w + 220.0f * s;
        const f32 kartX = std::fmod(t * 130.0f * s, kartSpan) - 110.0f * s;
        const f32 kartY = 12.0f * s + std::sin(t * 9.0f) * 1.6f * s;
        const Color tyre(0.10f, 0.11f, 0.14f);
        ui_.rect(kartX - 10.0f * s, kartY + 2.0f * s, 10.0f * s, 6.0f * s,
                 Color(0.70f, 0.74f, 0.86f, 0.18f));
        ui_.rect(kartX, kartY, 46.0f * s, 15.0f * s, Color(0.92f, 0.36f, 0.30f));
        ui_.rect(kartX + 6.0f * s, kartY - 11.0f * s, 17.0f * s, 11.0f * s,
                 Color(0.98f, 0.97f, 0.94f));
        ui_.rect(kartX + 9.0f * s, kartY - 7.0f * s, 4.0f * s, 4.0f * s,
                 Color(0.16f, 0.14f, 0.20f));
        ui_.rect(kartX + 17.0f * s, kartY - 7.0f * s, 4.0f * s, 4.0f * s,
                 Color(0.16f, 0.14f, 0.20f));
        ui_.rect(kartX - 3.0f * s, kartY + 11.0f * s, 13.0f * s, 9.0f * s, tyre);
        ui_.rect(kartX + 36.0f * s, kartY + 11.0f * s, 13.0f * s, 9.0f * s, tyre);
        ui_.rect(kartX + 44.0f * s, kartY - 2.0f * s, 6.0f * s, 4.0f * s,
                 Color(1.0f, 0.92f, 0.55f, 0.85f));
    }

    ui_.rect(0, h * 0.42f - 4 * s, w, 4 * s, kAccent);

    // Title bobs with a soft shadow and the subtitle breathes.
    const f32 bob = std::sin(t * 1.7f) * 3.0f * s;
    const f32 breathe = 0.5f + 0.5f * std::sin(t * 2.1f);
    ui_.textCentered(w * 0.5f + 3.0f * s, h * 0.14f + bob + 3.0f * s, 5.0f * s,
                     Color(0.02f, 0.03f, 0.06f, 0.55f), content_.brand().displayName);
    ui_.textCentered(w * 0.5f, h * 0.14f + bob, 5.0f * s, kWhite, content_.brand().displayName);
    ui_.textCentered(w * 0.5f, h * 0.24f, 2.0f * s,
                     Color(kDim.r + 0.30f * breathe, kDim.g + 0.28f * breathe,
                           kDim.b + 0.22f * breathe),
                     content_.brand().subtitle);

    const char* labels[static_cast<int>(MenuItem::Count)] = {
        "FREE BATTLE", "QUICK RACE", "SETTINGS", "EXIT"};

    const f32 panelW = 520.0f * s;
    const f32 panelH = 320.0f * s;
    const f32 panelX = (w - panelW) * 0.5f;
    const f32 panelY = h * 0.40f;
    drawPanel(panelX, panelY, panelW, panelH, kPanel, Color(0.20f, 0.30f, 0.48f));

    for (int i = 0; i < static_cast<int>(MenuItem::Count); ++i) {
        const f32 y = panelY + 36.0f * s + static_cast<f32>(i) * 58.0f * s;
        const bool selected = (i == menuIndex_);
        if (selected) {
            // Soft pulse so the highlighted row reads as live, plus a small
            // chevron that nudges toward the row.
            const f32 pulse = 0.5f + 0.5f * std::sin(t * 3.6f);
            ui_.rect(panelX + 18.0f * s, y - 8.0f * s, panelW - 36.0f * s, 44.0f * s,
                     Color(0.16f + 0.05f * pulse, 0.28f + 0.05f * pulse,
                           0.44f + 0.04f * pulse, 0.95f));
            ui_.rect(panelX + 18.0f * s, y - 8.0f * s, 4.0f * s, 44.0f * s, kAccent);
            ui_.text(panelX + 21.0f * s + pulse * 4.0f * s, y + 2.0f * s, 2.0f * s, kAccent, ">");
        }
        std::string label = labels[i];
        if (i == static_cast<int>(MenuItem::SelectRacers)) {
            label += "  < " + std::to_string(participants_) + " >";
        }
        ui_.text(panelX + 40.0f * s, y, 2.0f * s, selected ? kWhite : kDim, label);
    }

    ui_.textCentered(w * 0.5f, h * 0.90f, 1.5f * s, kDim,
                     std::string("UP / DOWN  -  SELECT      ") + glyphHint(InputGlyph::Confirm) +
                         "  -  CONFIRM      " + glyphHint(InputGlyph::Debug) + "  -  OVERLAY");

    if (!lastError_.empty()) {
        ui_.textCentered(w * 0.5f, h * 0.815f, 1.6f * s, Color(1.0f, 0.55f, 0.45f), lastError_);
    }
    const size_t issues = content_.errors().size() + content_.warnings().size();
    if (issues > 0) {
        ui_.text(12.0f * s, 12.0f * s, 1.4f * s, Color(1.0f, 0.75f, 0.4f),
                 "CONTENT ISSUES: " + std::to_string(issues) + " (SEE CONSOLE)");
    }
    ui_.textCentered(w * 0.5f, h * 0.955f, 1.3f * s, Color(0.45f, 0.5f, 0.6f),
                     "OBJECT KART ENGINE 0.1  -  " + std::string(platformKindName(platform_->kind())));
}

void GameApp::renderCharacterSelect()
{
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());

    ui_.textCentered(w * 0.5f, 34.0f * s, 3.0f * s, kWhite, "FREE BATTLE");
    const int count = static_cast<int>(content_.characters().size());
    const int trackCount = static_cast<int>(content_.tracks().size());
    if (count == 0 || trackCount == 0) {
        ui_.textCentered(w * 0.5f, h * 0.5f, 2.0f * s, kWhite, "NO CONTENT LOADED");
        return;
    }
    charIndex_ = std::max(0, std::min(count - 1, charIndex_));
    trackIndex_ = std::max(0, std::min(trackCount - 1, trackIndex_));
    const CharacterDef& character = content_.characters()[static_cast<size_t>(charIndex_)];
    const KartDef* kart = content_.findKart(character.kartId);
    const TrackDef& track = content_.tracks()[static_cast<size_t>(trackIndex_)];

    const f32 panelW = 860.0f * s;
    const f32 panelH = 420.0f * s;
    const f32 x = (w - panelW) * 0.5f;
    const f32 y = h * 0.17f;
    drawPanel(x, y, panelW, panelH, kPanel, kPanelBorder);

    ui_.rect(x + 36.0f * s, y + 40.0f * s, 120.0f * s, 120.0f * s,
             Color(character.color.r, character.color.g, character.color.b, 1.0f));
    ui_.border(x + 36.0f * s, y + 40.0f * s, 120.0f * s, 120.0f * s, 2.0f * s, kWhite);

    ui_.text(x + 176.0f * s, y + 40.0f * s, 2.4f * s, kWhite, character.displayName);
    ui_.text(x + 176.0f * s, y + 80.0f * s, 1.4f * s, kDim,
             "KART: " + (kart ? kart->displayName : std::string("fallback")));
    ui_.text(x + 176.0f * s, y + 108.0f * s, 1.4f * s, kDim,
             "TOP SPEED: " + std::to_string(kart ? static_cast<int>(kart->physics.maxSpeed * 3.6f) : 0) +
                 " KM/H");
    ui_.text(x + 176.0f * s, y + 136.0f * s, 1.4f * s, kDim,
             "AI SKILL: " + std::to_string(static_cast<int>(character.aiSkill * 100.0f)) + "%");
    if (!character.description.empty()) {
        ui_.text(x + 36.0f * s, y + 190.0f * s, 1.3f * s, kDim, character.description);
    }

    const int enabledRivals = enabledRivalCount();
    const int rivalCandidates = std::max(0, count - 1);
    std::string rivalSummary = "ALL";
    if (rivalCandidates > 0 && enabledRivals == 0) {
        rivalSummary = "NONE";
    } else if (enabledRivals < rivalCandidates) {
        rivalSummary = std::to_string(enabledRivals) + " SELECTED";
    }
    const char* rowLabels[6] = {"CHARACTER", "DIFFICULTY", "TRACK",
                                "OPPONENTS", "ENEMIES", "START RACE"};
    const std::string rowValues[6] = {
        character.displayName,
        difficultyName(difficultyIndex_),
        track.displayName + "  (" + std::to_string(lapSetting_) + " LAPS)",
        std::to_string(participants_),
        rivalSummary,
        ""};
    const f32 rowsX = x + 470.0f * s;
    for (int i = 0; i < 6; ++i) {
        const f32 rowY = y + 46.0f * s + static_cast<f32>(i) * 46.0f * s;
        const bool selected = (i == setupRow_);
        if (selected) {
            const f32 pulse = 0.5f + 0.5f * std::sin(uiTime_ * 3.6f);
            ui_.rect(rowsX - 14.0f * s, rowY - 8.0f * s, 350.0f * s, 40.0f * s,
                     Color(0.16f + 0.05f * pulse, 0.28f + 0.05f * pulse,
                           0.44f + 0.04f * pulse, 0.95f));
            ui_.rect(rowsX - 14.0f * s, rowY - 8.0f * s, 4.0f * s, 40.0f * s, kAccent);
        }
        ui_.text(rowsX, rowY, 1.3f * s, selected ? kWhite : kDim, rowLabels[i]);
        if (i < 5) {
            ui_.text(rowsX + 120.0f * s, rowY, 1.5f * s, selected ? kAccent : kWhite,
                     "< " + rowValues[i] + " >");
        }
    }

    if (difficultyIndex_ == 0) {
        ui_.text(x + 36.0f * s, y + 350.0f * s, 1.2f * s, kDim, "EASY: slower, less aggressive rivals");
    } else if (difficultyIndex_ == 2) {
        ui_.text(x + 36.0f * s, y + 350.0f * s, 1.2f * s, kDim, "HARD: faster rivals that commit to corners");
    } else {
        ui_.text(x + 36.0f * s, y + 350.0f * s, 1.2f * s, kDim, "NORMAL: balanced rival pace and aggression");
    }

    ui_.textCentered(w * 0.5f, h * 0.80f, 1.4f * s, kDim,
                     std::string("UP / DOWN  -  ROW      LEFT / RIGHT  -  CHANGE      ") +
                         glyphHint(InputGlyph::Confirm) + "  -  START RACE / EDIT ENEMIES      " +
                         glyphHint(InputGlyph::Cancel) + "  -  BACK");

    if (rivalSelectActive_) {
        ui_.rect(0, 0, w, h, Color(0.02f, 0.03f, 0.05f, 0.62f));
        const f32 rosterW = 560.0f * s;
        const f32 rosterH = 470.0f * s;
        const f32 rosterX = (w - rosterW) * 0.5f;
        const f32 rosterY = (h - rosterH) * 0.5f;
        drawPanel(rosterX, rosterY, rosterW, rosterH, kPanel, kPanelBorder);
        ui_.textCentered(w * 0.5f, rosterY + 24.0f * s, 2.4f * s, kWhite, "SELECT ENEMIES");
        ui_.textCentered(w * 0.5f, rosterY + 60.0f * s, 1.1f * s, kDim,
                         "RIVALS THAT CAN APPEAR IN THIS RACE");

        std::vector<size_t> candidates;
        for (size_t i = 0; i < content_.characters().size(); ++i) {
            if (content_.characters()[i].id != selectedCharacterId_) candidates.push_back(i);
        }
        const int visibleRows = 7;
        const int candidateCount = static_cast<int>(candidates.size());
        int first = 0;
        if (candidateCount > visibleRows) {
            first = std::max(0, std::min(candidateCount - visibleRows, rivalCursor_ - visibleRows / 2));
        }
        for (int row = 0; row < visibleRows && first + row < candidateCount; ++row) {
            const int index = first + row;
            const CharacterDef& rival = content_.characters()[candidates[static_cast<size_t>(index)]];
            const f32 rowY = rosterY + 100.0f * s + static_cast<f32>(row) * 42.0f * s;
            const bool selected = index == rivalCursor_;
            if (selected) {
                ui_.rect(rosterX + 30.0f * s, rowY - 6.0f * s, rosterW - 60.0f * s, 34.0f * s,
                         Color(0.16f, 0.28f, 0.44f, 0.95f));
            }
            ui_.rect(rosterX + 44.0f * s, rowY - 1.0f * s, 22.0f * s, 22.0f * s,
                     Color(rival.color.r, rival.color.g, rival.color.b, 1.0f));
            ui_.text(rosterX + 80.0f * s, rowY, 1.4f * s, selected ? kWhite : kDim,
                     isRivalEnabled(rival.id) ? "[X] " + rival.displayName
                                              : "[ ] " + rival.displayName);
        }
        ui_.textCentered(w * 0.5f, rosterY + rosterH - 26.0f * s, 1.2f * s, kDim,
                         std::string("UP / DOWN  -  PICK      ") + glyphHint(InputGlyph::Confirm) +
                             "  -  TOGGLE      " + glyphHint(InputGlyph::Cancel) + "  -  DONE");
    }
    if (showOverlay_) renderOverlay();
}

void GameApp::renderSettings()
{
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());

    ui_.textCentered(w * 0.5f, 40.0f * s, 3.0f * s, kWhite, "SETTINGS");

    const f32 panelW = 620.0f * s;
    const f32 panelH = 620.0f * s;
    const f32 x = (w - panelW) * 0.5f;
    const f32 y = h * 0.11f;
    drawPanel(x, y, panelW, panelH, kPanel, kPanelBorder);

    char buffer[13][96];
#if !defined(OK_3DS) && !defined(OK_VITA)
    static const int kRes[][2] = {{1280,720},{1600,900},{1920,1080},{2560,1440}};
#endif
    std::snprintf(buffer[0], sizeof(buffer[0]), "MASTER VOLUME: %.0f%%",
                  static_cast<double>(masterVolume_ * 100.0f));
    std::snprintf(buffer[1], sizeof(buffer[1]), "MUSIC VOLUME: %.0f%%",
                  static_cast<double>(musicVolume_ * 100.0f));
    std::snprintf(buffer[2], sizeof(buffer[2]), "SOUND EFFECTS: %.0f%%",
                  static_cast<double>(sfxVolume_ * 100.0f));
    std::snprintf(buffer[3], sizeof(buffer[3]), "ENGINE VOLUME: %.0f%%",
                  static_cast<double>(engineVolume_ * 100.0f));
    std::snprintf(buffer[4], sizeof(buffer[4]), "PERFORMANCE OVERLAY: %s", showOverlay_ ? "ON" : "OFF");
    std::snprintf(buffer[5], sizeof(buffer[5]), "CAMERA DISTANCE: %.1f", static_cast<double>(cameraDistance_));
    std::snprintf(buffer[6], sizeof(buffer[6]), "LAPS: %d", lapSetting_);
    std::snprintf(buffer[7], sizeof(buffer[7]), "CONTROLLER LAYOUT: %s",
                  inputPresetName(platform_->inputPreset()));
    std::snprintf(buffer[8], sizeof(buffer[8]), "SUN & SHADOWS: %s", sunShadows_ ? "ON" : "OFF");
    std::snprintf(buffer[9], sizeof(buffer[9]), "PSEUDO-3D / POTATO MODE: %s",
                  pseudo3D_ ? "ON" : "OFF");
#if defined(OK_3DS) || defined(OK_VITA)
    std::snprintf(buffer[10], sizeof(buffer[10]), "RESOLUTION: NATIVE");
    std::snprintf(buffer[11], sizeof(buffer[11]), "FULLSCREEN: N/A");
#else
    std::snprintf(buffer[10], sizeof(buffer[10]), "RESOLUTION: %dx%d", kRes[resolutionIndex_][0], kRes[resolutionIndex_][1]);
    std::snprintf(buffer[11], sizeof(buffer[11]), "FULLSCREEN: %s", platform_->isFullscreen() ? "ON" : "OFF");
#endif
    std::snprintf(buffer[12], sizeof(buffer[12]), "BACK");

    for (int i = 0; i < 13; ++i) {
        const f32 rowY = y + 26.0f * s + static_cast<f32>(i) * 47.0f * s;
        const bool selected = i == settingsIndex_;
        if (selected) {
            ui_.rect(x + 16.0f * s, rowY - 8.0f * s, panelW - 32.0f * s, 40.0f * s,
                     Color(0.16f, 0.28f, 0.44f, 0.95f));
            ui_.rect(x + 16.0f * s, rowY - 8.0f * s, 4.0f * s, 40.0f * s, kAccent);
        }
        ui_.text(x + 36.0f * s, rowY, 1.7f * s, selected ? kWhite : kDim, buffer[i]);
        // Volume rows also show the resulting bus at a glance.
        if (i < 4) {
            const f32 value = i == 0 ? masterVolume_ : i == 1 ? musicVolume_ : i == 2 ? sfxVolume_ : engineVolume_;
            const f32 barW = 150.0f * s;
            const f32 barX = x + panelW - barW - 32.0f * s;
            ui_.rect(barX, rowY + 2.0f * s, barW, 12.0f * s, Color(0.12f, 0.16f, 0.24f, 0.9f));
            ui_.rect(barX, rowY + 2.0f * s, barW * value, 12.0f * s,
                     selected ? kAccent : Color(0.38f, 0.62f, 0.90f));
        }
    }

    ui_.textCentered(w * 0.5f, h * 0.90f, 1.5f * s, kDim,
                     std::string("UP / DOWN  -  SELECT      LEFT / RIGHT  -  CHANGE      ") +
                         glyphHint(InputGlyph::Cancel) + "  -  BACK");
    ui_.text(w - 240.0f * s, 12.0f * s, 1.3f * s, kDim,
             "PACKS: " + std::to_string(content_.packs().size()));
    if (showOverlay_) renderOverlay();
}

void GameApp::renderRace()
{
    renderer_->beginFrame(Color(0.45f, 0.68f, 0.92f));

    if (race_) {
        const std::vector<Racer>& racers = race_->racers();
        gatherRenderBodies();

        bool pseudoRendered = false;
        if (pseudo3D_ && renderer_->supportsPseudo3D()) {
            Pseudo3DView view;
            view.cameraPos = camera_.eye;
            // Use the camera's actual horizontal facing, not the unblended
            // follow yaw. This keeps the Mode 7 floor and the billboards in
            // sync when the player looks behind (the chase eye moves to the
            // opposite side of the kart).
            view.cameraYaw = std::atan2(camera_.forward.x, camera_.forward.z);
            view.focal = 1.0f / std::tan(maxf(camera_.fovY, 0.1f) * 0.5f);
            view.aspect = static_cast<f32>(renderer_->width()) /
                          maxf(1.0f, static_cast<f32>(renderer_->height()));
            // A level camera puts the horizon exactly at mid-screen; the floor
            // shader and the billboard projection then agree on every pixel.
            view.horizon = 0.5f;
            view.trackMin = pseudoTrackMin_;
            view.trackSize = maxf(pseudoTrackSize_, 1.0f);
            view.skyTop = Color(0.22f, 0.40f, 0.72f);
            view.skyBottom = Color(0.62f, 0.78f, 0.96f);
            view.fogColor = Color(0.58f, 0.70f, 0.84f);
            view.fogDistance = 170.0f;
            view.scanlines = true;
            if (renderer_->beginPseudo3D()) {
                renderer_->drawPseudo3DFloor(view);
                renderRacePseudo();
                renderer_->endPseudo3D();
                pseudoRendered = true;
            }
        }

        if (!pseudoRendered) {
        if (sunShadows_ && !renderBodies_.empty()) {
            const size_t playerIndex = static_cast<size_t>(race_->playerIndex());
            const Vec3 focus = renderBodies_[playerIndex].position;
            if (renderer_->beginShadowPass(focus, 24.0f)) {
                const f32 rangeSq = 34.0f * 34.0f;
                for (size_t i = 0; i < kartVisuals_.size() && i < renderBodies_.size(); ++i) {
                    if (!kartVisuals_[i]) continue;
                    if (lengthSq(renderBodies_[i].position - focus) > rangeSq) continue;
                    kartVisuals_[i]->render(*renderer_, renderBodies_[i]);
                }
                renderer_->endShadowPass();
            }
        }

        Material trackMaterial;
        trackMaterial.tint = Color(1, 1, 1, 1);
        renderer_->drawMesh(trackVisual_.mesh, Mat4::identity(), trackMaterial);
        skidMarks_.render(*renderer_);

        Material itemMaterial;
        itemMaterial.tint = Color(1, 1, 1, 1);
        const f32 time = race_->raceTime();
        // Radius-aware frustum test (see sphereInView). The previous test
        // projected only the kart's ground point and kept it solely inside a
        // +/-1.05 NDC box, so a kart or character popped out the moment that
        // point left the screen or crossed the near plane.
#ifndef OK_3DS
        const f32 cullAspect = renderer_->height() > 0
                                   ? static_cast<f32>(renderer_->width()) /
                                         static_cast<f32>(renderer_->height())
                                   : 1.7778f;
#endif
        auto inView = [&](const Vec3& pos, f32 radius) {
#ifdef OK_3DS
            // Culling math (sphere-vs-frustum with a view-matrix multiply per
            // object) costs more on the 3DS ARM9 than drawing the handful of
            // extra objects it would remove. Skip culling on 3DS to keep the
            // frame rate up; PC keeps the accurate test.
            (void)pos; (void)radius;
            return true;
#else
            return sphereInView(camera_, cullAspect, pos, radius);
#endif
        };
        for (const ItemBoxState& box : race_->itemBoxes()) {
            if (!box.active) continue;
            Vec3 center = race_->track().pointAt(box.arc) +
                          race_->track().rightAt(box.arc) * box.lateral;
            center.y = 0.85f + std::sin(time * 2.4f + box.arc) * 0.12f;
            if (!inView(center, 1.5f)) continue;
            const Mat4 model = Mat4::rotationY(time * 1.7f + box.arc) * Mat4::translation(center);
            renderer_->drawMesh(itemBoxMesh_, model, itemMaterial);
        }
        for (const ProjectileState& projectile : race_->projectiles()) {
            if (!inView(projectile.position, 1.0f)) continue;
            const Mat4 model = Mat4::rotationY(time * 9.0f) * Mat4::translation(projectile.position);
            renderer_->drawMesh(projectileMesh_, model, itemMaterial);
        }

        for (size_t i = 0; i < racers.size() && i < kartVisuals_.size() &&
                           i < renderBodies_.size(); ++i) {
            if (!kartVisuals_[i]) continue;
            const KartBody& body = renderBodies_[i];
            if (!inView(body.position, 2.0f)) continue;
            kartVisuals_[i]->render(*renderer_, body);
        }

        // Characters are alpha blended: draw far-to-near for stable sorting.
        // Distances are precomputed once (and honour the replay player
        // position override) instead of being recomputed per comparison.
        charDistSq_.assign(characterVisuals_.size(), 0.0f);
        characterDrawOrder_.clear();
        for (size_t i = 0; i < characterVisuals_.size(); ++i) {
            if (!characterVisuals_[i]) continue;
            // Use the sprite anchor, not the raw simulation position: it is
            // already interpolated, so sorting and culling match what is drawn.
            Vec3 pos = characterVisuals_[i]->anchor();
            if (replayActive_ && i < replayBodies_.size()) pos = replayBodies_[i].position;
            if (i < racers.size() && !inView(pos, 2.0f)) continue;
            charDistSq_[i] = lengthSq(pos - camera_.eye);
            characterDrawOrder_.push_back(i);
        }
        std::sort(characterDrawOrder_.begin(), characterDrawOrder_.end(),
                  [this](size_t a, size_t b) { return charDistSq_[a] > charDistSq_[b]; });
        // A hit is telegraphed by a fast blink while the kart is invulnerable,
        // so the player can see the stun window without a separate icon.
        for (size_t index : characterDrawOrder_) {
            if (!replayActive_ && index < racers.size()) {
                const f32 invuln = racers[index].controller.body().invulnTimer;
                if (invuln > 0.0f && std::fmod(invuln * 10.0f, 1.0f) < 0.45f) continue;
            }
            characterVisuals_[index]->render(*renderer_);
        }

        // Render ghost replay (if available) as a translucent-ish kart. Hidden
        // during the countdown: sample zero is the old spawn point, so it would
        // otherwise sit right on top of a kart on the grid.
        // The ghost is a no-collision replay of the player. In a race with AI
        // opponents it reads as a duplicate racer with a broken hitbox (and it
        // can use a different kart from the current selection), so only show
        // it when there is no field to confuse it with.
        if (hasGhost_ && ghostVisual_ && !ghostSamples_.empty() && race_ &&
            race_->racers().size() <= 1 &&
            race_->state() != RaceState::Countdown && race_->raceTime() > 1.0f) {
            const f32 t = race_->raceTime();
            // Binary search for bracketing samples (O(log n)).
            auto git = std::lower_bound(ghostSamples_.begin(), ghostSamples_.end(), t,
                                        [](const GhostSample& s, f32 v) { return s.time < v; });
            size_t idx = (git == ghostSamples_.begin()) ? 0 : static_cast<size_t>(git - ghostSamples_.begin()) - 1;
            if (idx + 1 >= ghostSamples_.size() && ghostSamples_.size() > 1)
                idx = ghostSamples_.size() - 2;
            KartBody ghostBody;
            if (idx + 1 < ghostSamples_.size()) {
                const GhostSample& a = ghostSamples_[idx];
                const GhostSample& b = ghostSamples_[idx + 1];
                const f32 span = b.time - a.time;
                const f32 frac = span > 0.0001f ? (t - a.time) / span : 0.0f;
                ghostBody.position = a.position + (b.position - a.position) * clampf(frac, 0.0f, 1.0f);
                ghostBody.yaw = lerpAngle(a.yaw, b.yaw, clampf(frac, 0.0f, 1.0f));
            } else if (!ghostSamples_.empty()) {
                ghostBody.position = ghostSamples_.back().position;
                ghostBody.yaw = ghostSamples_.back().yaw;
            }
            if (!inView(ghostBody.position, 2.0f)) { /* skip */ } else {
            ghostVisual_->render(*renderer_, ghostBody);
            if (ghostCharacter_) {
                ghostCharacter_->update(ghostBody.position, ghostBody.yaw, camera_.eye);
                ghostCharacter_->render(*renderer_);
            }
            }
        }

        particles_.render(*renderer_);
        }
    }

    ui_.begin(*renderer_, renderer_->width(), renderer_->height());
    renderRaceHud();
    if (state_ == State::Results && !replayActive_) {
        renderResults();
    } else if (paused_) {
        renderPauseOverlay();
    }
    if (showOverlay_) renderOverlay();
    ui_.end(*renderer_);
    renderer_->endFrame();
}

void GameApp::gatherRenderBodies()
{
    if (!race_) return;
    const std::vector<Racer>& racers = race_->racers();
    renderBodies_.resize(racers.size());
    for (size_t i = 0; i < racers.size(); ++i) {
        KartBody body = racers[i].controller.body();
        if (replayActive_ && i < replayBodies_.size()) {
            // The recorded body carries drift, boost and lean too, so the
            // replayed karts animate exactly as they did in the race.
            body = replayBodies_[i];
        } else {
            // Interpolate between the previous and current fixed sim steps so
            // the kart glides instead of snapping on each 60 Hz tick.
            const KartBody& prev = racers[i].controller.previousBody();
            const f32 a = race_->renderAlpha();
            body.position = prev.position + (body.position - prev.position) * a;
            body.yaw = lerpAngle(prev.yaw, body.yaw, a);
            body.wheelSpin = lerpf(prev.wheelSpin, body.wheelSpin, a);
            body.steerVisual = lerpf(prev.steerVisual, body.steerVisual, a);
            body.bodyLean = lerpf(prev.bodyLean, body.bodyLean, a);
            body.bodyPitch = lerpf(prev.bodyPitch, body.bodyPitch, a);
        }
        renderBodies_[i] = body;
    }
}

void GameApp::renderRacePseudo()
{
    if (!race_ || renderBodies_.empty()) return;

    // Match the yaw the pseudo floor and billboard camera were built with, so
    // sprite facing and culling follow the camera during look-behind too.
    const f32 pseudoYaw = std::atan2(camera_.forward.x, camera_.forward.z);
    const Vec3 camForward(std::sin(pseudoYaw), 0.0f, std::cos(pseudoYaw));
    auto visible = [&](const Vec3& pos, f32 radius) {
        const Vec3 delta = pos - camera_.eye;
        if (dot(delta, camForward) < -radius) return false;
        return lengthSq(delta) < 150.0f * 150.0f;
    };

    const f32 time = race_->raceTime();
    const Color white(1, 1, 1, 1);
    const Rect full{0.0f, 0.0f, 1.0f, 1.0f};

    // Props stay simple pixel billboards. They are drawn before the karts so a
    // nearer racer always wins the depth test.
    if (itemSprite_ != kInvalidTexture) {
        for (const ItemBoxState& box : race_->itemBoxes()) {
            if (!box.active) continue;
            Vec3 center = race_->track().pointAt(box.arc) +
                          race_->track().rightAt(box.arc) * box.lateral;
            center.y = 0.85f + std::sin(time * 2.4f + box.arc) * 0.12f;
            if (!visible(center, 1.0f)) continue;
            renderer_->drawBillboard(itemSprite_, center, 1.0f, 1.0f, Vec2(0.5f, 0.5f),
                                     full, white, 0.0f, false);
        }
    }
    if (projectileSprite_ != kInvalidTexture) {
        for (const ProjectileState& projectile : race_->projectiles()) {
            if (!visible(projectile.position, 0.5f)) continue;
            renderer_->drawBillboard(projectileSprite_, projectile.position, 0.7f, 0.7f,
                                     Vec2(0.5f, 0.5f), full, white, 0.0f, false);
        }
    }

    // Back-to-front so the depth test and the painter's order agree.
    charDistSq_.assign(renderBodies_.size(), 0.0f);
    characterDrawOrder_.clear();
    for (size_t i = 0; i < renderBodies_.size(); ++i) {
        charDistSq_[i] = lengthSq(renderBodies_[i].position - camera_.eye);
        characterDrawOrder_.push_back(i);
    }
    std::sort(characterDrawOrder_.begin(), characterDrawOrder_.end(),
              [this](size_t a, size_t b) { return charDistSq_[a] > charDistSq_[b]; });

    for (size_t index : characterDrawOrder_) {
        if (index >= renderBodies_.size()) continue;
        const KartBody& body = renderBodies_[index];
        if (!visible(body.position, 2.0f)) continue;
        if (index < kartVisuals_.size() && kartVisuals_[index]) {
            kartVisuals_[index]->renderPseudo(*renderer_, body.position, body.yaw, camForward);
        }
        if (index < characterVisuals_.size() && characterVisuals_[index]) {
            characterVisuals_[index]->update(body.position, body.yaw, camera_.eye);
            characterVisuals_[index]->render(*renderer_);
        }
    }
}

bool GameApp::buildPseudoSprites(std::string& error)
{
    auto upload = [&](const std::vector<u8>& pixels, int size) -> TextureHandle {
        return renderer_->createTexture(pixels.data(), size, size, TextureFilter::Nearest);
    };

    // 16x16 item box: pale border, warm face and a dark question mark block.
    {
        constexpr int kSize = 16;
        std::vector<u8> pixels(kSize * kSize * 4, 0);
        auto put = [&](int x, int y, const Color& c) {
            const size_t o = (static_cast<size_t>(y) * kSize + static_cast<size_t>(x)) * 4;
            pixels[o + 0] = static_cast<u8>(clampf(c.r, 0.0f, 1.0f) * 255.0f);
            pixels[o + 1] = static_cast<u8>(clampf(c.g, 0.0f, 1.0f) * 255.0f);
            pixels[o + 2] = static_cast<u8>(clampf(c.b, 0.0f, 1.0f) * 255.0f);
            pixels[o + 3] = static_cast<u8>(clampf(c.a, 0.0f, 1.0f) * 255.0f);
        };
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const bool border = x == 0 || y == 0 || x == kSize - 1 || y == kSize - 1;
                if (border) {
                    put(x, y, Color(0.95f, 0.95f, 1.0f, 1.0f));
                } else if ((x + y) % 7 == 0) {
                    put(x, y, Color(0.72f, 0.42f, 0.08f, 1.0f));
                } else {
                    put(x, y, Color(1.0f, 0.74f, 0.18f, 1.0f));
                }
            }
        }
        itemSprite_ = upload(pixels, kSize);
    }

    // 8x8 projectile: a chunky orange ball with a hot core.
    {
        constexpr int kSize = 8;
        std::vector<u8> pixels(kSize * kSize * 4, 0);
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const int dx = x - 3;
                const int dy = y - 3;
                if (dx * dx + dy * dy > 12) continue;
                const size_t o = (static_cast<size_t>(y) * kSize + static_cast<size_t>(x)) * 4;
                const bool core = dx * dx + dy * dy < 4;
                pixels[o + 0] = core ? 255 : 240;
                pixels[o + 1] = core ? 220 : 120;
                pixels[o + 2] = core ? 120 : 24;
                pixels[o + 3] = 255;
            }
        }
        projectileSprite_ = upload(pixels, kSize);
    }

    if (itemSprite_ == kInvalidTexture || projectileSprite_ == kInvalidTexture) {
        error = "could not upload pseudo-3D prop sprites";
        return false;
    }
    return true;
}

void GameApp::renderRaceHud()
{
    if (!race_) return;
    if (replayActive_) {
        const f32 s = uiScale();
        const f32 w = static_cast<f32>(renderer_->width());
        ui_.textCentered(w * 0.5f, 60.0f * s, 2.6f * s, kAccent, "REPLAY");
        ui_.textCentered(w * 0.5f, 92.0f * s, 1.4f * s, kDim,
                         glyphHint(InputGlyph::Confirm) + "  -  SKIP TO LEADERBOARD");
    }
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());
    const std::vector<Racer>& racers = race_->racers();
    const Racer& player = racers[static_cast<size_t>(race_->playerIndex())];

    // Position.
    drawPanel(16.0f * s, 16.0f * s, 190.0f * s, 66.0f * s, kPanel,
              Color(0.2f, 0.3f, 0.45f));
    ui_.text(28.0f * s, 26.0f * s, 3.0f * s, kWhite,
             std::to_string(player.place) + "/" + std::to_string(racers.size()));
    ui_.text(30.0f * s, 64.0f * s, 1.2f * s, kDim, "POSITION");

    // Lap.
    drawPanel(w - 190.0f * s, 16.0f * s, 174.0f * s, 66.0f * s, kPanel,
              Color(0.2f, 0.3f, 0.45f));
    ui_.text(w - 176.0f * s, 26.0f * s, 3.0f * s, kWhite,
             std::to_string(std::min(player.lap, lapSetting_)) + "/" + std::to_string(lapSetting_));
    ui_.text(w - 176.0f * s, 64.0f * s, 1.2f * s, kDim, "LAP");

    // Timer.
    ui_.textCentered(w * 0.5f, 22.0f * s, 2.4f * s, kWhite, formatTime(race_->raceTime()));

    // Speed. During the replay the readout follows the replayed kart, not the
    // parked simulation, so the HUD keeps matching what is on screen.
    const size_t playerIndex = static_cast<size_t>(race_->playerIndex());
    const KartBody& body = (replayActive_ && playerIndex < replayBodies_.size())
                               ? replayBodies_[playerIndex]
                               : player.controller.body();
    drawPanel(16.0f * s, h - 96.0f * s, 220.0f * s, 78.0f * s, kPanel,
              Color(0.2f, 0.3f, 0.45f));
    const int speedKmh = (replayActive_ && playerIndex < replayBodies_.size())
                             ? static_cast<int>(std::fabs(body.forwardSpeed) * 3.6f)
                             : static_cast<int>(player.controller.speedKmh());
    ui_.text(30.0f * s, h - 86.0f * s, 3.2f * s, kWhite, std::to_string(speedKmh));
    ui_.text(110.0f * s, h - 72.0f * s, 1.3f * s, kDim, "KM/H");
    ui_.text(30.0f * s, h - 42.0f * s, 1.1f * s, kDim,
             std::string("SURFACE: ") + surfaceName(body.surface) +
                 (body.drifting ? "  DRIFT" : "") + (body.boosting ? "  BOOST" : "") +
                 (race_->playerShieldRemaining() > 0.0f ? "  SHIELD" : ""));

    // Item slot.
    drawPanel(w - 210.0f * s, h - 96.0f * s, 194.0f * s, 78.0f * s, kPanel,
              Color(0.2f, 0.3f, 0.45f));
    ui_.text(w - 196.0f * s, h - 84.0f * s, 1.2f * s, kDim, "ITEM");
    ui_.rect(w - 186.0f * s, h - 66.0f * s, 56.0f * s, 40.0f * s,
             Color(0.15f, 0.17f, 0.22f, 0.9f));
    const ItemDef* heldItem = race_->playerHeldItem();
    const Color itemColor = !heldItem ? Color(0.45f, 0.5f, 0.6f)
                            : heldItem->behaviour == ItemBehaviour::Boost ? kAccent
                            : heldItem->behaviour == ItemBehaviour::Shield ? Color(0.45f, 0.8f, 1.0f)
                                                                           : Color(1.0f, 0.5f, 0.35f);
    ui_.text(w - 166.0f * s, h - 54.0f * s, 2.0f * s, itemColor, heldItem ? "*" : "-");
    ui_.text(w - 120.0f * s, h - 62.0f * s, 1.1f * s, kDim,
             heldItem ? heldItem->displayName : "NO ITEM");
    ui_.text(w - 120.0f * s, h - 42.0f * s, 1.0f * s, kDim,
             race_->playerShieldRemaining() > 0.0f
                 ? std::string("SHIELD ACTIVE")
                 : glyphHint(InputGlyph::Item) + "  USE");

    // Drift charge meter: charge tiers are the core skill feedback.
    if (body.drifting) {
        const f32 maxCharge = maxf(0.1f, player.physics.driftChargeMax);
        // The top tier is the full bar. Charge keeps accumulating past the
        // ultra threshold, but without this clamp a drift released the instant
        // it reached tier 3 drew an almost-full bar.
        const f32 ratio = body.driftTier >= 3 ? 1.0f
                                              : clampf(body.driftCharge / maxCharge, 0.0f, 1.0f);
        const f32 barX = 30.0f * s;
        const f32 barY = h - 126.0f * s;
        const f32 barW = 190.0f * s;
        const f32 barH = 10.0f * s;
        ui_.rect(barX, barY, barW, barH, Color(0.08f, 0.10f, 0.15f, 0.9f));
        const Color tierColor = body.driftTier >= 3   ? Color(0.95f, 0.45f, 0.95f)
                                : body.driftTier == 2 ? Color(1.0f, 0.65f, 0.20f)
                                : body.driftTier == 1 ? Color(0.40f, 0.70f, 1.0f)
                                                      : Color(0.90f, 0.92f, 0.96f);
        ui_.rect(barX, barY, barW * ratio, barH, tierColor);
        if (body.driftTier > 0) {
            // Tick marks sit on the real tier thresholds, not on even quarters.
            const f32 marks[3] = {player.physics.miniTurboThreshold,
                                  player.physics.superMiniTurboThreshold,
                                  player.physics.ultraMiniTurboThreshold};
            for (int tier = 0; tier < body.driftTier && tier < 3; ++tier) {
                const f32 cx = barX + barW * clampf(marks[tier] / maxCharge, 0.0f, 1.0f);
                ui_.rect(cx - 1.5f * s, barY - 2.0f * s, 3.0f * s, barH + 4.0f * s, tierColor);
            }
        }
        ui_.text(barX + barW + 8.0f * s, barY - 2.0f * s, 1.1f * s, tierColor,
                 body.driftTier > 0 ? "TURBO " + std::to_string(body.driftTier) : "DRIFT");
    }

    renderMinimap();

    // Countdown / GO.
    if (race_->state() == RaceState::Countdown) {
        const int number = static_cast<int>(std::ceil(race_->countdownRemaining() - 0.6f));
        const std::string text = number > 0 ? std::to_string(number) : "GO!";
        ui_.textCentered(w * 0.5f, h * 0.36f, 9.0f * s, kWhite, text);
    } else if (race_->state() == RaceState::Racing && race_->raceTime() < 1.2f) {
        ui_.textCentered(w * 0.5f, h * 0.36f, 9.0f * s, kAccent, "GO!");
    }

    if (player.lap >= lapSetting_ && !player.finished && race_->state() == RaceState::Racing) {
        ui_.textCentered(w * 0.5f, h * 0.16f, 2.4f * s, kAccent, "FINAL LAP");
    }

    const std::string hint = glyphHint(InputGlyph::Accelerate) + "/" +
                             glyphHint(InputGlyph::Brake) + "  DRIVE     " +
                             glyphHint(InputGlyph::Drift) + "  DRIFT     " +
                             glyphHint(InputGlyph::Item) + "  ITEM     " +
                             glyphHint(InputGlyph::LookBehind) + "  LOOK BACK     " +
                             glyphHint(InputGlyph::Pause) + "  PAUSE     " +
                             glyphHint(InputGlyph::Debug) + "  OVERLAY";
    ui_.textCentered(w * 0.5f, h - 22.0f * s, 1.1f * s, Color(0.85f, 0.88f, 0.95f, 0.8f), hint);
}

void GameApp::renderMinimap()
{
    if (!race_) return;
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());
    // Small translucent map pinned to the right edge under the lap readout.
    // No panel border: it is a HUD hint, not another panel competing for space.
    const f32 mapW = 176.0f * s;
    const f32 mapH = 92.0f * s;
    const f32 mapX = w - mapW - 10.0f * s;
    const f32 mapY = 92.0f * s;
    ui_.rect(mapX, mapY, mapW, mapH, Color(0.04f, 0.06f, 0.1f, 0.42f));

    f32 minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (const TrackSample& sample : race_->track().samples()) {
        minX = minf(minX, sample.position.x);
        maxX = maxf(maxX, sample.position.x);
        minZ = minf(minZ, sample.position.z);
        maxZ = maxf(maxZ, sample.position.z);
    }
    const f32 pad = 6.0f * s;
    const f32 spanX = maxf(1.0f, maxX - minX);
    const f32 spanZ = maxf(1.0f, maxZ - minZ);
    const f32 scaleX = (mapW - pad * 2.0f) / spanX;
    const f32 scaleZ = (mapH - pad * 2.0f) / spanZ;
    const f32 scale = minf(scaleX, scaleZ);
    const f32 offsetX = mapX + (mapW - spanX * scale) * 0.5f;
    const f32 offsetY = mapY + (mapH - spanZ * scale) * 0.5f;

    auto mapPoint = [&](const Vec3& position) {
        return Vec2(offsetX + (position.x - minX) * scale, offsetY + (position.z - minZ) * scale);
    };

    const std::vector<TrackSample>& samples = race_->track().samples();
    for (size_t i = 0; i < samples.size(); i += 4) {
        const Vec2 point = mapPoint(samples[i].position);
        ui_.rect(point.x - 0.8f * s, point.y - 0.8f * s, 1.6f * s, 1.6f * s,
                 Color(0.55f, 0.6f, 0.7f, 0.55f));
    }
    const std::vector<Racer>& racers = race_->racers();
    for (size_t i = 0; i < racers.size(); ++i) {
        Vec3 position = racers[i].controller.body().position;
        if (replayActive_ && i < replayBodies_.size()) position = replayBodies_[i].position;
        const Vec2 point = mapPoint(position);
        const bool isPlayer = racers[i].isPlayer;
        const Color color = isPlayer ? Color(1.0f, 1.0f, 1.0f)
                                     : racers[i].character->color;
        const f32 size = (isPlayer ? 4.0f : 3.0f) * s;
        ui_.rect(point.x - size * 0.5f, point.y - size * 0.5f, size, size,
                 Color(color.r, color.g, color.b, isPlayer ? 1.0f : 0.9f));
    }
}

void GameApp::renderPauseOverlay()
{
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());
    ui_.rect(0, 0, w, h, Color(0.02f, 0.03f, 0.05f, 0.62f));

    const f32 panelW = 420.0f * s;
    const f32 panelH = 260.0f * s;
    const f32 x = (w - panelW) * 0.5f;
    const f32 y = (h - panelH) * 0.5f;
    drawPanel(x, y, panelW, panelH, kPanel, kPanelBorder);
    ui_.textCentered(w * 0.5f, y + 26.0f * s, 3.0f * s, kWhite, "PAUSED");

    const char* options[3] = {"RESUME", "RESTART RACE", "QUIT TO MENU"};
    for (int i = 0; i < 3; ++i) {
        const f32 rowY = y + 100.0f * s + static_cast<f32>(i) * 46.0f * s;
        const bool selected = i == pauseIndex_;
        if (selected) {
            ui_.rect(x + 24.0f * s, rowY - 6.0f * s, panelW - 48.0f * s, 36.0f * s,
                     Color(0.16f, 0.28f, 0.44f, 0.95f));
        }
        ui_.text(x + 44.0f * s, rowY, 1.8f * s, selected ? kWhite : kDim, options[i]);
    }
    ui_.textCentered(w * 0.5f, y + panelH - 24.0f * s, 1.2f * s, kDim,
                     std::string("UP / DOWN  -  SELECT      ") + glyphHint(InputGlyph::Confirm) +
                         "  -  CONFIRM");
}

void GameApp::renderResults()
{
    if (!race_) return;
    const f32 s = uiScale();
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 h = static_cast<f32>(renderer_->height());
    ui_.rect(0, 0, w, h, Color(0.02f, 0.03f, 0.05f, 0.70f));

    const f32 panelW = 760.0f * s;
    const f32 panelH = 500.0f * s;
    const f32 x = (w - panelW) * 0.5f;
    const f32 y = (h - panelH) * 0.5f;
    drawPanel(x, y, panelW, panelH, kPanel, kPanelBorder);

    ui_.textCentered(w * 0.5f, y + 26.0f * s, 3.2f * s, kWhite, "RESULTS");
    ui_.textCentered(w * 0.5f, y + 80.0f * s, 1.4f * s, kDim,
                     race_->track().def().displayName + "   -   " +
                         std::to_string(lapSetting_) + " LAPS");

    const std::vector<int>& standings = race_->standings();
    const std::vector<Racer>& racers = race_->racers();
    for (size_t i = 0; i < standings.size(); ++i) {
        const Racer& racer = racers[static_cast<size_t>(standings[i])];
        const f32 rowY = y + 120.0f * s + static_cast<f32>(i) * 38.0f * s;
        if (racer.isPlayer) {
            ui_.rect(x + 24.0f * s, rowY - 6.0f * s, panelW - 48.0f * s, 32.0f * s,
                     Color(0.16f, 0.28f, 0.44f, 0.85f));
        }
        const Color color = racer.character ? racer.character->color : kWhite;
        ui_.rect(x + 34.0f * s, rowY, 18.0f * s, 18.0f * s, color);
        ui_.text(x + 64.0f * s, rowY, 1.6f * s, kWhite, std::to_string(i + 1));
        ui_.text(x + 110.0f * s, rowY, 1.6f * s, racer.isPlayer ? kAccent : kWhite,
                 racer.character ? racer.character->displayName : "UNKNOWN");
        if (racer.finished) {
            ui_.text(x + panelW - 240.0f * s, rowY, 1.4f * s, kDim, formatTime(racer.finishTime));
        } else {
            ui_.text(x + panelW - 240.0f * s, rowY, 1.4f * s, kDim, "LAP " +
                     std::to_string(std::min(racer.lap, lapSetting_)) + " / " +
                     std::to_string(lapSetting_));
        }
        ui_.text(x + panelW - 110.0f * s, rowY, 1.4f * s, kDim,
                 racer.finished ? "FINISHED" : "RACING");
    }

    ui_.textCentered(w * 0.5f, y + panelH - 56.0f * s, 1.5f * s, kAccent,
                     glyphHint(InputGlyph::Confirm) + "  -  MAIN MENU        " +
                         glyphHint(InputGlyph::Restart) + "  -  RACE AGAIN");
}

void GameApp::renderOverlay()
{
    const f32 s = maxf(1.0f, uiScale() * 0.85f);
    const f32 w = static_cast<f32>(renderer_->width());
    const f32 x = w - 330.0f * s;
    const f32 y = 100.0f * s;
    const f32 panelW = 330.0f * s;

    char line[20][112];
    int lines = 0;
    std::snprintf(line[lines], sizeof(line[lines]), "FPS %.1f   FRAME %.2fMS",
                  static_cast<double>(averageFps_), static_cast<double>(frameMs_));
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "UPDATE %.2fMS",
                  static_cast<double>(updateMs_));
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "DRAWS %d   TRIS %d",
                  renderer_->stats().drawCalls, renderer_->stats().triangles);
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "OBJECTS %d   PARTICLES %d/%d   MARKS %d",
                  renderer_->stats().visibleObjects, particles_.count(),
                  ParticleSystem::capacity(), skidMarks_.count());
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "PROFILE %s",
                  platformKindName(platform_->kind()));
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "INPUT %s",
                  inputDeviceKindName(platform_->inputDeviceKind()));
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "DEVICE %s",
                  platform_->inputDeviceName().c_str());
    ++lines;
    std::snprintf(line[lines], sizeof(line[lines]), "LAYOUT %s",
                  inputPresetName(platform_->inputPreset()));
    ++lines;

    // Live kart telemetry: the handling tuner reads straight off this panel.
    if (race_ && !race_->racers().empty()) {
        const Racer& player = race_->racers()[static_cast<size_t>(race_->playerIndex())];
        const KartBody& body = player.controller.body();
        std::snprintf(line[lines], sizeof(line[lines]), "SPEED %.1f M/S  ACCEL %+.1f",
                      static_cast<double>(body.forwardSpeed),
                      static_cast<double>(body.acceleration));
        ++lines;
        std::snprintf(line[lines], sizeof(line[lines]), "STEER %+.2f  SLIP %+.1f DEG",
                      static_cast<double>(body.steerSmooth),
                      static_cast<double>(rad2deg(body.driftAngle)));
        ++lines;
        std::snprintf(line[lines], sizeof(line[lines]), "DRIFT %s  DIR %+d  CHARGE %.2f  T%d",
                      body.drifting ? "ON" : "OFF", body.driftDirection,
                      static_cast<double>(body.driftCharge), body.drifting ? body.driftTier : 0);
        ++lines;
        std::snprintf(line[lines], sizeof(line[lines]), "BOOST %s  T%d  %.2fS",
                      body.boosting ? "ON" : "OFF", body.boostTier,
                      static_cast<double>(body.boostTimer));
        ++lines;
        const f32 gripNow = body.drifting
                                ? player.physics.grip * player.physics.driftGripMultiplier +
                                      player.physics.driftLateralFriction
                                : player.physics.grip;
        std::snprintf(line[lines], sizeof(line[lines]), "SURFACE %s  GRIP %.1f  LAT %+.1f",
                      surfaceName(body.surface),
                      static_cast<double>(gripNow * surfaceParams(body.surface).gripScale),
                      static_cast<double>(body.lateralSpeed));
        ++lines;
        std::snprintf(line[lines], sizeof(line[lines]), "AIR %s  RESPAWNS %d  ITEMS %d",
                      body.airborne ? "YES" : "NO", race_->playerRespawns(), player.itemsUsed);
        ++lines;
    }

    const f32 panelH = 20.0f * s + static_cast<f32>(lines) * 22.0f * s;
    ui_.rect(x, y, panelW, panelH, Color(0.02f, 0.03f, 0.05f, 0.82f));
    ui_.border(x, y, panelW, panelH, 1.0f, Color(0.3f, 0.45f, 0.65f, 0.8f));
    for (int i = 0; i < lines; ++i) {
        ui_.text(x + 10.0f * s, y + 10.0f * s + static_cast<f32>(i) * 22.0f * s, 1.25f * s,
                 i == 0 ? kAccent : kWhite, line[i]);
    }
}

} // namespace ok
