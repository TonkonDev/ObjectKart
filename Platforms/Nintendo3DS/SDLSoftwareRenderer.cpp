#include "SDLSoftwareRenderer.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ok {

namespace {
constexpr f32 kNearW = 0.08f;

SDL_Color toSDL(const Color& color)
{
    SDL_Color out;
    out.r = static_cast<Uint8>(clampf(color.r, 0.0f, 1.0f) * 255.0f + 0.5f);
    out.g = static_cast<Uint8>(clampf(color.g, 0.0f, 1.0f) * 255.0f + 0.5f);
    out.b = static_cast<Uint8>(clampf(color.b, 0.0f, 1.0f) * 255.0f + 0.5f);
    out.a = static_cast<Uint8>(clampf(color.a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return out;
}

} // namespace

SDL_Texture* SDLSoftwareRenderer::textureFor(TextureHandle handle) const
{
    if (handle == kInvalidTexture || handle > textures_.size()) return nullptr;
    return textures_[handle - 1];
}

bool SDLSoftwareRenderer::init(void* nativeWindow, int width, int height)
{
    shutdown();
    window_ = static_cast<SDL_Window*>(nativeWindow);
    if (!window_) return false;

    renderer_ = SDL_CreateRenderer(window_, -1, 0);
    if (!renderer_) {
        // Some SDL video drivers do not expose the generic renderer list;
        // the 3DS framebuffer can still be wrapped directly.
        log::warn(std::string("SDL_CreateRenderer failed, trying software surface: ") +
                  SDL_GetError());
        if (SDL_Surface* surface = SDL_GetWindowSurface(window_)) {
            renderer_ = SDL_CreateSoftwareRenderer(surface);
        }
    }
    if (!renderer_) {
        log::error(std::string("SDL renderer unavailable: ") + SDL_GetError());
        return false;
    }
    log::info("3DS: SDL renderer ready");

    int outputWidth = width;
    int outputHeight = height;
    SDL_GetRendererOutputSize(renderer_, &outputWidth, &outputHeight);
    if (outputWidth <= 0 || outputHeight <= 0) {
        outputWidth = width;
        outputHeight = height;
    }
    width_ = outputWidth;
    height_ = outputHeight;
    meshes_.clear();
    textures_.clear();
    triangles_.reserve(8192);
    uiTriangles_.reserve(1024);
    clipScratch_.reserve(8192);
    stats_ = RenderStats();
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    return true;
}

void SDLSoftwareRenderer::shutdown()
{
    if (renderer_) {
        for (SDL_Texture* texture : textures_) {
            if (texture) SDL_DestroyTexture(texture);
        }
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    textures_.clear();
    meshes_.clear();
    triangles_.clear();
    uiTriangles_.clear();
    clipScratch_.clear();
    window_ = nullptr;
    width_ = 0;
    height_ = 0;
}

MeshHandle SDLSoftwareRenderer::createMesh(const std::vector<Vertex>& vertices,
                                           const std::vector<u32>& indices)
{
    if (!renderer_ || vertices.empty() || indices.empty()) return kInvalidMesh;
    MeshData mesh;
    mesh.vertices = vertices;
    mesh.indices = indices;
    mesh.alive = true;
    meshes_.push_back(std::move(mesh));
    return static_cast<MeshHandle>(meshes_.size());
}

void SDLSoftwareRenderer::destroyMesh(MeshHandle mesh)
{
    if (mesh == kInvalidMesh || mesh > meshes_.size()) return;
    MeshData& data = meshes_[mesh - 1];
    data.alive = false;
    data.vertices.clear();
    data.indices.clear();
}

TextureHandle SDLSoftwareRenderer::createTexture(const u8* rgba, int width, int height,
                                                 TextureFilter filter)
{
    if (!renderer_ || !rgba || width <= 0 || height <= 0) return kInvalidTexture;

    // PICA200 textures top out at 1024 px. The character atlases are allowed to
    // be larger in content so desktop can use crisp art; shrink a copy here and
    // keep the normalized UVs valid.
    std::vector<u8> downscaled;
    if (width > 1024 || height > 1024) {
        const f32 scale = minf(1024.0f / static_cast<f32>(width),
                               1024.0f / static_cast<f32>(height));
        const int scaledWidth = std::max(1, static_cast<int>(static_cast<f32>(width) * scale));
        const int scaledHeight = std::max(1, static_cast<int>(static_cast<f32>(height) * scale));
        downscaled.resize(static_cast<size_t>(scaledWidth * scaledHeight * 4));
        for (int y = 0; y < scaledHeight; ++y) {
            const int sourceY = y * height / scaledHeight;
            for (int x = 0; x < scaledWidth; ++x) {
                const int sourceX = x * width / scaledWidth;
                const u8* source = rgba + (static_cast<size_t>(sourceY) * width + sourceX) * 4;
                u8* dest = downscaled.data() + (static_cast<size_t>(y) * scaledWidth + x) * 4;
                dest[0] = source[0];
                dest[1] = source[1];
                dest[2] = source[2];
                dest[3] = source[3];
            }
        }
        log::warn("3DS texture " + std::to_string(width) + "x" + std::to_string(height) +
                  " downscaled to " + std::to_string(scaledWidth) + "x" +
                  std::to_string(scaledHeight));
        rgba = downscaled.data();
        width = scaledWidth;
        height = scaledHeight;
    }

    SDL_Texture* texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_STATIC, width, height);
    if (!texture) {
        log::warn(std::string("3DS texture creation failed: ") + SDL_GetError());
        return kInvalidTexture;
    }
    if (SDL_UpdateTexture(texture, nullptr, rgba, width * 4) != 0) {
        log::warn(std::string("3DS texture upload failed: ") + SDL_GetError());
        SDL_DestroyTexture(texture);
        return kInvalidTexture;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, filter == TextureFilter::Nearest ? SDL_ScaleModeNearest
                                                                     : SDL_ScaleModeLinear);
    textures_.push_back(texture);
    return static_cast<TextureHandle>(textures_.size());
}

bool SDLSoftwareRenderer::supportsTextureFormat(TextureFormat format) const
{
    return format == TextureFormat::RGBA8;
}

TextureHandle SDLSoftwareRenderer::createTexture(const TextureDesc& desc)
{
    if (desc.format == TextureFormat::RGBA8 && desc.data) {
        return createTexture(desc.data, desc.width, desc.height, desc.filter);
    }
    return kInvalidTexture;
}

void SDLSoftwareRenderer::destroyTexture(TextureHandle texture)
{
    if (texture == kInvalidTexture || texture > textures_.size()) return;
    SDL_Texture*& slot = textures_[texture - 1];
    if (slot) SDL_DestroyTexture(slot);
    slot = nullptr;
}

void SDLSoftwareRenderer::beginFrame(const Color& clearColor)
{
    if (!renderer_) return;
    stats_ = RenderStats();
    triangles_.clear();
    uiTriangles_.clear();
    SDL_SetRenderDrawColor(renderer_, static_cast<Uint8>(clampf(clearColor.r, 0.0f, 1.0f) * 255.0f),
                           static_cast<Uint8>(clampf(clearColor.g, 0.0f, 1.0f) * 255.0f),
                           static_cast<Uint8>(clampf(clearColor.b, 0.0f, 1.0f) * 255.0f), 255);
    SDL_RenderClear(renderer_);
}

void SDLSoftwareRenderer::setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye)
{
    (void)eye;
    view_ = view;
    projection_ = projection;
    viewProj_ = view_ * projection_;
    cameraRight_ = Vec3(view_.m[0], view_.m[4], view_.m[8]);
    if (lengthSq(cameraRight_) < 1e-5f) cameraRight_ = Vec3(1.0f, 0.0f, 0.0f);
    cameraRight_ = normalize(cameraRight_);
}

SDLSoftwareRenderer::ClipVertex SDLSoftwareRenderer::transformVertex(const Vertex& vertex,
                                                                     const Mat4& model,
                                                                     const Color& tint,
                                                                     bool unlit) const
{
    const Vec3 world = model.transformPoint(vertex.pos);
    f32 light = 1.0f;
    if (!unlit) {
        static const Vec3 sun = normalize(Vec3(0.35f, 0.82f, 0.45f));
        const Vec3 normal = normalize(model.transformDirection(vertex.normal));
        light = 0.58f + 0.42f * maxf(0.0f, dot(normal, sun));
    }
    const Color lit(vertex.color.r * tint.r * light, vertex.color.g * tint.g * light,
                    vertex.color.b * tint.b * light, vertex.color.a * tint.a);

    ClipVertex out;
    out.x = world.x * viewProj_.m[0] + world.y * viewProj_.m[4] + world.z * viewProj_.m[8] +
            viewProj_.m[12];
    out.y = world.x * viewProj_.m[1] + world.y * viewProj_.m[5] + world.z * viewProj_.m[9] +
            viewProj_.m[13];
    out.z = world.x * viewProj_.m[2] + world.y * viewProj_.m[6] + world.z * viewProj_.m[10] +
            viewProj_.m[14];
    out.w = world.x * viewProj_.m[3] + world.y * viewProj_.m[7] + world.z * viewProj_.m[11] +
            viewProj_.m[15];
    out.uv = vertex.uv;
    out.color = lit;
    return out;
}

SDLSoftwareRenderer::ClipVertex SDLSoftwareRenderer::transformPoint(const Vec3& position,
                                                                    const Vec2& uv,
                                                                    const Color& color) const
{
    ClipVertex out;
    out.x = position.x * viewProj_.m[0] + position.y * viewProj_.m[4] +
            position.z * viewProj_.m[8] + viewProj_.m[12];
    out.y = position.x * viewProj_.m[1] + position.y * viewProj_.m[5] +
            position.z * viewProj_.m[9] + viewProj_.m[13];
    out.z = position.x * viewProj_.m[2] + position.y * viewProj_.m[6] +
            position.z * viewProj_.m[10] + viewProj_.m[14];
    out.w = position.x * viewProj_.m[3] + position.y * viewProj_.m[7] +
            position.z * viewProj_.m[11] + viewProj_.m[15];
    out.uv = uv;
    out.color = color;
    return out;
}

void SDLSoftwareRenderer::pushTriangle(const ClipVertex& a, const ClipVertex& b,
                                       const ClipVertex& c, SDL_Texture* texture,
                                       bool additive)
{
    if (width_ <= 0 || height_ <= 0) return;
    DrawTriangle triangle;
    triangle.texture = texture;
    triangle.additive = additive;
    const f32 d0 = a.z / maxf(a.w, 1e-5f);
    const f32 d1 = b.z / maxf(b.w, 1e-5f);
    const f32 d2 = c.z / maxf(c.w, 1e-5f);
    triangle.depth = minf(minf(d0, d1), d2);

    const ClipVertex* source[3] = {&a, &b, &c};
    for (int i = 0; i < 3; ++i) {
        const ClipVertex& v = *source[i];
        const f32 invW = 1.0f / maxf(v.w, 1e-5f);
        const f32 ndcX = v.x * invW;
        const f32 ndcY = v.y * invW;
        triangle.v[i].position.x = (ndcX * 0.5f + 0.5f) * static_cast<f32>(width_);
        triangle.v[i].position.y = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<f32>(height_);
        triangle.v[i].tex_coord.x = v.uv.x;
        triangle.v[i].tex_coord.y = v.uv.y;
        triangle.v[i].color = toSDL(v.color);
    }
    triangles_.push_back(triangle);
    ++stats_.triangles;
}

void SDLSoftwareRenderer::pushClippedTriangle(const ClipVertex& a, const ClipVertex& b,
                                              const ClipVertex& c, SDL_Texture* texture,
                                              bool additive)
{
    const ClipVertex* input[3] = {&a, &b, &c};
    ClipVertex output[4];
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        const ClipVertex& current = *input[i];
        const ClipVertex& next = *input[(i + 1) % 3];
        const bool currentInside = current.w >= kNearW;
        const bool nextInside = next.w >= kNearW;
        if (currentInside) output[count++] = current;
        if (currentInside != nextInside) {
            const f32 denom = next.w - current.w;
            const f32 t = std::fabs(denom) > 1e-6f ? (kNearW - current.w) / denom : 0.0f;
            ClipVertex hit;
            hit.x = current.x + (next.x - current.x) * t;
            hit.y = current.y + (next.y - current.y) * t;
            hit.z = current.z + (next.z - current.z) * t;
            hit.w = kNearW;
            hit.uv = Vec2(current.uv.x + (next.uv.x - current.uv.x) * t,
                          current.uv.y + (next.uv.y - current.uv.y) * t);
            hit.color = lerpColor(current.color, next.color, t);
            output[count++] = hit;
        }
        if (count >= 4) break;
    }
    if (count == 3) {
        pushTriangle(output[0], output[1], output[2], texture, additive);
    } else if (count == 4) {
        pushTriangle(output[0], output[1], output[2], texture, additive);
        pushTriangle(output[0], output[2], output[3], texture, additive);
    }
}

void SDLSoftwareRenderer::pushQuad(const ClipVertex& tl, const ClipVertex& tr,
                                   const ClipVertex& br, const ClipVertex& bl,
                                   SDL_Texture* texture, bool additive)
{
    pushClippedTriangle(tl, tr, br, texture, additive);
    pushClippedTriangle(tl, br, bl, texture, additive);
}

void SDLSoftwareRenderer::drawMesh(MeshHandle mesh, const Mat4& model,
                                   const Material& material)
{
    if (!renderer_ || mesh == kInvalidMesh || mesh > meshes_.size()) return;
    const MeshData& data = meshes_[mesh - 1];
    if (!data.alive || data.vertices.empty() || data.indices.empty()) return;

    const SDL_Texture* rawTexture =
        material.texture == kInvalidTexture || material.texture > textures_.size()
            ? nullptr
            : textures_[material.texture - 1];
    SDL_Texture* texture = const_cast<SDL_Texture*>(rawTexture);
    clipScratch_.resize(data.vertices.size());
    for (size_t i = 0; i < data.vertices.size(); ++i) {
        clipScratch_[i] = transformVertex(data.vertices[i], model, material.tint, material.unlit);
    }
    for (size_t i = 0; i + 2 < data.indices.size(); i += 3) {
        const u32 ia = data.indices[i];
        const u32 ib = data.indices[i + 1];
        const u32 ic = data.indices[i + 2];
        if (ia >= clipScratch_.size() || ib >= clipScratch_.size() ||
            ic >= clipScratch_.size()) {
            continue;
        }
        pushClippedTriangle(clipScratch_[ia], clipScratch_[ib], clipScratch_[ic], texture,
                            false);
    }
    ++stats_.visibleObjects;
}

void SDLSoftwareRenderer::drawBillboard(TextureHandle texture, const Vec3& position, f32 width,
                                        f32 height, const Vec2& pivot, const Rect& uv,
                                        const Color& tint, f32 rotationRadians, bool additive)
{
    if (!renderer_ || texture == kInvalidTexture || texture > textures_.size()) return;
    SDL_Texture* sdlTexture = textures_[texture - 1];
    if (!sdlTexture) return;

    Vec3 right(cameraRight_.x, 0.0f, cameraRight_.z);
    if (lengthSq(right) < 1e-5f) right = Vec3(1.0f, 0.0f, 0.0f);
    right = normalize(right);
    const Vec3 up(0.0f, 1.0f, 0.0f);

    const f32 cr = std::cos(rotationRadians);
    const f32 sr = std::sin(rotationRadians);
    auto corner = [&](f32 x, f32 y) {
        const f32 rx = x * cr - y * sr;
        const f32 ry = x * sr + y * cr;
        return position + right * rx + up * ry;
    };

    const f32 left = -pivot.x * width;
    const f32 rightEdge = (1.0f - pivot.x) * width;
    const f32 top = pivot.y * height;
    const f32 bottom = -(1.0f - pivot.y) * height;

    const Vec2 uvTL(uv.x, uv.y);
    const Vec2 uvTR(uv.x + uv.w, uv.y);
    const Vec2 uvBR(uv.x + uv.w, uv.y + uv.h);
    const Vec2 uvBL(uv.x, uv.y + uv.h);
    const ClipVertex tl = transformPoint(corner(left, top), uvTL, tint);
    const ClipVertex tr = transformPoint(corner(rightEdge, top), uvTR, tint);
    const ClipVertex br = transformPoint(corner(rightEdge, bottom), uvBR, tint);
    const ClipVertex bl = transformPoint(corner(left, bottom), uvBL, tint);
    pushQuad(tl, tr, br, bl, sdlTexture, additive);
    ++stats_.visibleObjects;
}

void SDLSoftwareRenderer::drawWorldQuad(TextureHandle texture, const Vec3& a, const Vec3& b,
                                        const Vec3& c, const Vec3& d, const Color& tint,
                                        bool additive)
{
    if (!renderer_ || texture == kInvalidTexture || texture > textures_.size()) return;
    SDL_Texture* sdlTexture = textures_[texture - 1];
    if (!sdlTexture) return;
    const Vec2 uv0(0.0f, 0.0f);
    const Vec2 uv1(1.0f, 0.0f);
    const Vec2 uv2(1.0f, 1.0f);
    const Vec2 uv3(0.0f, 1.0f);
    pushQuad(transformPoint(a, uv0, tint), transformPoint(b, uv1, tint),
             transformPoint(c, uv2, tint), transformPoint(d, uv3, tint), sdlTexture, additive);
    ++stats_.visibleObjects;
}

void SDLSoftwareRenderer::beginUI(int width, int height)
{
    (void)width;
    (void)height;
    uiTriangles_.clear();
}

void SDLSoftwareRenderer::pushUI(const SDL_Vertex& a, const SDL_Vertex& b,
                                 const SDL_Vertex& c, SDL_Texture* texture)
{
    UITriangle triangle;
    triangle.v[0] = a;
    triangle.v[1] = b;
    triangle.v[2] = c;
    triangle.texture = texture;
    uiTriangles_.push_back(triangle);
}

void SDLSoftwareRenderer::drawUIQuad(TextureHandle texture, const Rect& dest, const Rect& uv,
                                     const Color& tint)
{
    if (!renderer_) return;
    SDL_Texture* sdlTexture =
        texture == kInvalidTexture || texture > textures_.size() ? nullptr : textures_[texture - 1];
    const SDL_Color color = toSDL(tint);

    SDL_Vertex tl;
    tl.position = SDL_FPoint{dest.x, dest.y};
    tl.tex_coord = SDL_FPoint{uv.x, uv.y};
    tl.color = color;
    SDL_Vertex tr;
    tr.position = SDL_FPoint{dest.x + dest.w, dest.y};
    tr.tex_coord = SDL_FPoint{uv.x + uv.w, uv.y};
    tr.color = color;
    SDL_Vertex br;
    br.position = SDL_FPoint{dest.x + dest.w, dest.y + dest.h};
    br.tex_coord = SDL_FPoint{uv.x + uv.w, uv.y + uv.h};
    br.color = color;
    SDL_Vertex bl;
    bl.position = SDL_FPoint{dest.x, dest.y + dest.h};
    bl.tex_coord = SDL_FPoint{uv.x, uv.y + uv.h};
    bl.color = color;

    pushUI(tl, tr, br, sdlTexture);
    pushUI(tl, br, bl, sdlTexture);
    stats_.triangles += 2;
}

void SDLSoftwareRenderer::flushTriangles()
{
    if (!renderer_ || triangles_.empty()) return;
    std::stable_sort(triangles_.begin(), triangles_.end(),
                     [](const DrawTriangle& a, const DrawTriangle& b) {
                         return a.depth > b.depth;
                     });

    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(3072);
    indices.reserve(4608);
    SDL_Texture* currentTexture = nullptr;
    bool currentAdditive = false;
    bool active = false;

    auto flushBatch = [&]() {
        if (vertices.empty()) return;
        SDL_SetRenderDrawBlendMode(renderer_,
                                   currentAdditive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(renderer_, currentTexture, vertices.data(),
                           static_cast<int>(vertices.size()), indices.data(),
                           static_cast<int>(indices.size()));
        ++stats_.drawCalls;
        vertices.clear();
        indices.clear();
    };

    for (const DrawTriangle& triangle : triangles_) {
        if (!active || triangle.texture != currentTexture ||
            triangle.additive != currentAdditive) {
            flushBatch();
            currentTexture = triangle.texture;
            currentAdditive = triangle.additive;
            active = true;
        }
        const int base = static_cast<int>(vertices.size());
        vertices.push_back(triangle.v[0]);
        vertices.push_back(triangle.v[1]);
        vertices.push_back(triangle.v[2]);
        indices.push_back(base);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
    }
    flushBatch();
    triangles_.clear();
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
}

void SDLSoftwareRenderer::flushUI()
{
    if (!renderer_ || uiTriangles_.empty()) return;
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(uiTriangles_.size() * 3);
    indices.reserve(uiTriangles_.size() * 3);
    SDL_Texture* currentTexture = nullptr;
    bool active = false;

    auto flushBatch = [&]() {
        if (vertices.empty()) return;
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(renderer_, currentTexture, vertices.data(),
                           static_cast<int>(vertices.size()), indices.data(),
                           static_cast<int>(indices.size()));
        ++stats_.drawCalls;
        vertices.clear();
        indices.clear();
    };

    for (const UITriangle& triangle : uiTriangles_) {
        if (!active || triangle.texture != currentTexture) {
            flushBatch();
            currentTexture = triangle.texture;
            active = true;
        }
        const int base = static_cast<int>(vertices.size());
        vertices.push_back(triangle.v[0]);
        vertices.push_back(triangle.v[1]);
        vertices.push_back(triangle.v[2]);
        indices.push_back(base);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
    }
    flushBatch();
    uiTriangles_.clear();
}

void SDLSoftwareRenderer::endUI()
{
    // UI is submitted in endFrame after the depth-sorted 3D pass.
}

void SDLSoftwareRenderer::endFrame()
{
    if (!renderer_) return;
    flushTriangles();
    flushUI();
    // SDLPlatform::present() is a no-op on 3DS; the software framebuffer is
    // presented here so the game loop mirrors the desktop path.
    SDL_RenderPresent(renderer_);
}

void SDLSoftwareRenderer::resize(int width, int height)
{
    if (width > 0) width_ = width;
    if (height > 0) height_ = height;
}

} // namespace ok
