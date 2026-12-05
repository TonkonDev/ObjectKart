#include "gfx/TextureCache.h"

#include "assets/ImageIO.h"
#include "gfx/GL.h"

namespace sdk {

const TextureCache::Entry& TextureCache::get(const std::string& path)
{
    auto found = entries_.find(path);
    if (found != entries_.end()) return found->second;

    Entry entry;
    std::string error;
    ImageData image;
    if (path.empty() || !loadImageRGBA(path, image, error)) {
        entry.failed = true;
        entries_.emplace(path, entry);
        return entries_[path];
    }

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, image.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);

    entry.texture = texture;
    entry.width = image.width;
    entry.height = image.height;
    auto inserted = entries_.emplace(path, entry);
    return inserted.first->second;
}

void TextureCache::invalidate(const std::string& path)
{
    auto found = entries_.find(path);
    if (found == entries_.end()) return;
    if (found->second.texture != 0) glDeleteTextures(1, &found->second.texture);
    entries_.erase(found);
}

void TextureCache::clear()
{
    for (auto& pair : entries_) {
        if (pair.second.texture != 0) glDeleteTextures(1, &pair.second.texture);
    }
    entries_.clear();
}

} // namespace sdk
