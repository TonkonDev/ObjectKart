#include "core/ImportPlan.h"

#include "assets/ImageIO.h"
#include "platform/PathUtil.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <map>

namespace sdk {
namespace {

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string format(const char* fmt, ...)
{
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

bool parseEmotionToken(const std::string& token, Emotion& emotion)
{
    const std::string key = lower(token);
    bool ok = false;
    const Emotion parsed = emotionFromKey(key, ok);
    if (ok) {
        emotion = parsed;
        return true;
    }
    return false;
}

} // namespace

bool parseSpriteFileName(const std::string& fileStem, Emotion& emotion, int& direction)
{
    // Split into alphabetic and numeric tokens so "normal_00", "00-normal" and
    // "Sad 15 copy" all work without guessing alphabetical order.
    std::vector<std::string> words;
    std::string current;
    bool currentIsDigit = false;
    for (size_t i = 0; i < fileStem.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(fileStem[i]);
        const bool isDigit = std::isdigit(c) != 0;
        const bool isAlpha = std::isalpha(c) != 0;
        if (!isDigit && !isAlpha) {
            if (!current.empty()) {
                words.push_back(current);
                current.clear();
            }
            currentIsDigit = false;
            continue;
        }
        if (!current.empty() && isDigit != currentIsDigit) {
            words.push_back(current);
            current.clear();
        }
        currentIsDigit = isDigit;
        current.push_back(static_cast<char>(c));
    }
    if (!current.empty()) words.push_back(current);

    bool foundEmotion = false;
    bool foundDirection = false;
    for (const std::string& word : words) {
        if (!foundEmotion) {
            Emotion parsed = Emotion::Normal;
            if (parseEmotionToken(word, parsed)) {
                emotion = parsed;
                foundEmotion = true;
                continue;
            }
        }
        if (!foundDirection && !word.empty() &&
            std::isdigit(static_cast<unsigned char>(word[0]))) {
            try {
                const int value = std::stoi(word);
                if (value >= 0 && value < kDirectionCount) {
                    direction = value;
                    foundDirection = true;
                }
            } catch (...) {
                // Ignore numbers that do not fit; they stay unmapped.
            }
        }
    }
    return foundEmotion && foundDirection;
}

ImportPlan planDirectoryImport(const Character& character, const std::vector<std::string>& files)
{
    ImportPlan plan;
    std::map<int, std::string> occupied; // emotion * 16 + direction -> source
    int detected = 0;

    for (const std::string& path : files) {
        const std::string ext = fsx::extension(path);
        if (!isSupportedImageExtension(ext)) {
            plan.unsupported.push_back(fsx::fileName(path));
            continue;
        }
        Emotion emotion = Emotion::Normal;
        int direction = 0;
        if (!parseSpriteFileName(fsx::stem(path), emotion, direction)) {
            plan.unrecognised.push_back(fsx::fileName(path));
            continue;
        }
        ++detected;
        const int key = static_cast<int>(emotion) * kDirectionCount + direction;
        ImportAssignment assignment;
        assignment.emotion = emotion;
        assignment.direction = direction;
        assignment.sourcePath = path;
        if (occupied.count(key) != 0) {
            assignment.duplicate = true;
            ++plan.duplicateCount;
            plan.messages.push_back(format("Duplicate assignment: %s and %s both map to %s / %02d.",
                                           fsx::fileName(occupied[key]).c_str(),
                                           fsx::fileName(path).c_str(),
                                           emotionDisplayName(emotion), direction));
        } else {
            occupied[key] = path;
        }
        if (character.slot(emotion, direction).hasSprite()) {
            assignment.replacesExisting = true;
            ++plan.replacementCount;
        }
        plan.assignments.push_back(assignment);
    }

    // Missing slots for emotions touched by this import.
    std::map<int, int> perEmotionFound;
    for (const auto& entry : occupied) perEmotionFound[entry.first / kDirectionCount] += 1;
    for (int e = 0; e < kEmotionCount; ++e) {
        auto found = perEmotionFound.find(e);
        if (found == perEmotionFound.end()) continue;
        const int missing = kDirectionCount - found->second;
        if (missing > 0) {
            plan.missingCount += missing;
            plan.messages.push_back(format("%s: %d direction(s) will still be missing.",
                                           emotionDisplayName(static_cast<Emotion>(e)), missing));
        }
    }

    plan.messages.push_back(format("Detected %d sprite file(s).", detected));
    return plan;
}

ImportPlan planEmotionImport(const Character& character, Emotion emotion,
                             const std::vector<std::string>& files)
{
    ImportPlan plan;
    std::map<int, std::string> occupied;
    int detected = 0;
    int nextFree = 0;
    for (const std::string& path : files) {
        const std::string ext = fsx::extension(path);
        if (!isSupportedImageExtension(ext)) {
            plan.unsupported.push_back(fsx::fileName(path));
            continue;
        }
        Emotion parsedEmotion = emotion;
        int direction = 0;
        const bool fromName = parseSpriteFileName(fsx::stem(path), parsedEmotion, direction);
        ImportAssignment assignment;
        assignment.emotion = emotion; // mode A always fills the selected emotion
        assignment.direction = direction;
        assignment.sourcePath = path;

        if (!fromName) {
            // Keep the file for manual assignment instead of guessing.
            plan.unrecognised.push_back(fsx::fileName(path));
            continue;
        }
        ++detected;
        while (nextFree < kDirectionCount && occupied.count(nextFree) != 0) ++nextFree;
        if (occupied.count(direction) != 0) {
            // Try the next free slot rather than overwriting silently.
            while (nextFree < kDirectionCount && occupied.count(nextFree) != 0) ++nextFree;
            if (nextFree < kDirectionCount) {
                assignment.direction = nextFree;
                plan.messages.push_back(
                    format("%s: direction %02d was already used, placed at %02d instead.",
                           fsx::fileName(path).c_str(), direction, nextFree));
            }
        }
        const int key = assignment.direction;
        if (occupied.count(key) != 0) {
            assignment.duplicate = true;
            ++plan.duplicateCount;
            plan.messages.push_back(format("Duplicate assignment: %s and %s both map to %s / %02d.",
                                           fsx::fileName(occupied[key]).c_str(),
                                           fsx::fileName(path).c_str(),
                                           emotionDisplayName(emotion), assignment.direction));
        } else {
            occupied[key] = path;
        }
        if (character.slot(emotion, assignment.direction).hasSprite()) {
            assignment.replacesExisting = true;
            ++plan.replacementCount;
        }
        plan.assignments.push_back(assignment);
    }
    plan.missingCount = kDirectionCount - static_cast<int>(occupied.size());
    if (plan.missingCount > 0) {
        plan.messages.push_back(format("%d direction(s) of %s will still be empty.",
                                       plan.missingCount, emotionDisplayName(emotion)));
    }
    plan.messages.push_back(format("Mapped %d image(s).", detected));
    return plan;
}

bool scanCharacterDirectory(const std::string& directory, std::vector<std::string>& files,
                            std::string& error)
{
    files.clear();
    std::vector<fsx::DirItem> items;
    if (!fsx::listDirectory(directory, items, error)) return false;
    std::sort(items.begin(), items.end(), [](const fsx::DirItem& a, const fsx::DirItem& b) {
        return a.name < b.name;
    });
    for (const fsx::DirItem& item : items) {
        const std::string full = fsx::join(directory, item.name);
        if (item.isDirectory) {
            std::vector<fsx::DirItem> inner;
            std::string innerError;
            if (!fsx::listDirectory(full, inner, innerError)) continue;
            std::sort(inner.begin(), inner.end(), [](const fsx::DirItem& a, const fsx::DirItem& b) {
                return a.name < b.name;
            });
            for (const fsx::DirItem& child : inner) {
                if (child.isDirectory) continue;
                if (isSupportedImageExtension(fsx::extension(child.name))) {
                    files.push_back(fsx::join(full, child.name));
                }
            }
        } else if (isSupportedImageExtension(fsx::extension(item.name))) {
            files.push_back(full);
        }
    }
    return true;
}

} // namespace sdk
