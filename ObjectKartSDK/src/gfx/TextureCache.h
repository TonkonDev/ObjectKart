#pragma once

#include <string>
#include <unordered_map>

namespace sdk {

// Decodes each image at most once and keeps the resulting GL texture.
// Decoding is only for previews; the file on disk is never touched.
class TextureCache {
public:
    struct Entry {
        unsigned int texture = 0;
        int width = 0;
        int height = 0;
        bool failed = false;
    };

    const Entry& get(const std::string& path);
    void invalidate(const std::string& path);
    void clear();
    size_t size() const { return entries_.size(); }

private:
    std::unordered_map<std::string, Entry> entries_;
};

} // namespace sdk
