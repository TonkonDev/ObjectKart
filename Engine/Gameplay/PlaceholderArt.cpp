#include "Gameplay/PlaceholderArt.h"

#include <cmath>

namespace ok {

namespace {

struct Canvas {
    std::vector<u8>& pixels;
    int width;
    int height;

    void blend(int x, int y, const Color& color, f32 alpha)
    {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        alpha = clampf(alpha, 0.0f, 1.0f);
        if (alpha <= 0.0f) return;
        u8* p = &pixels[(static_cast<size_t>(y) * static_cast<size_t>(width) +
                         static_cast<size_t>(x)) * 4u];
        const f32 srcA = clampf(color.a, 0.0f, 1.0f) * alpha;
        const f32 dstA = static_cast<f32>(p[3]) / 255.0f;
        const f32 outA = srcA + dstA * (1.0f - srcA);
        if (outA <= 0.0001f) {
            p[0] = p[1] = p[2] = p[3] = 0;
            return;
        }
        const f32 sr = color.r * 255.0f;
        const f32 sg = color.g * 255.0f;
        const f32 sb = color.b * 255.0f;
        p[0] = static_cast<u8>((sr * srcA + static_cast<f32>(p[0]) * dstA * (1.0f - srcA)) / outA);
        p[1] = static_cast<u8>((sg * srcA + static_cast<f32>(p[1]) * dstA * (1.0f - srcA)) / outA);
        p[2] = static_cast<u8>((sb * srcA + static_cast<f32>(p[2]) * dstA * (1.0f - srcA)) / outA);
        p[3] = static_cast<u8>(outA * 255.0f);
    }

    void fillEllipse(f32 cx, f32 cy, f32 rx, f32 ry, const Color& color)
    {
        if (rx <= 0.0f || ry <= 0.0f) return;
        const int x0 = static_cast<int>(std::floor(cx - rx));
        const int x1 = static_cast<int>(std::ceil(cx + rx));
        const int y0 = static_cast<int>(std::floor(cy - ry));
        const int y1 = static_cast<int>(std::ceil(cy + ry));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const f32 nx = (static_cast<f32>(x) + 0.5f - cx) / rx;
                const f32 ny = (static_cast<f32>(y) + 0.5f - cy) / ry;
                if (nx * nx + ny * ny <= 1.0f) blend(x, y, color, 1.0f);
            }
        }
    }

    void fillRect(f32 x, f32 y, f32 w, f32 h, const Color& color)
    {
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const int x1 = static_cast<int>(std::ceil(x + w));
        const int y1 = static_cast<int>(std::ceil(y + h));
        for (int py = y0; py < y1; ++py)
            for (int px = x0; px < x1; ++px) blend(px, py, color, 1.0f);
    }

    void fillPolygon(const f32* xs, const f32* ys, int count, const Color& color)
    {
        if (count < 3) return;
        f32 minY = ys[0], maxY = ys[0];
        f32 minX = xs[0], maxX = xs[0];
        for (int i = 1; i < count; ++i) {
            minY = minf(minY, ys[i]);
            maxY = maxf(maxY, ys[i]);
            minX = minf(minX, xs[i]);
            maxX = maxf(maxX, xs[i]);
        }
        for (int y = static_cast<int>(std::floor(minY)); y <= static_cast<int>(std::ceil(maxY)); ++y) {
            for (int x = static_cast<int>(std::floor(minX)); x <= static_cast<int>(std::ceil(maxX)); ++x) {
                bool inside = false;
                for (int i = 0, j = count - 1; i < count; j = i++) {
                    const f32 yi = ys[i];
                    const f32 yj = ys[j];
                    if ((yi > y) != (yj > y)) {
                        const f32 t = (static_cast<f32>(y) - yi) / (yj - yi);
                        if (static_cast<f32>(x) < xs[i] + t * (xs[j] - xs[i])) inside = !inside;
                    }
                }
                if (inside) blend(x, y, color, 1.0f);
            }
        }
    }

    void thickLine(f32 x0, f32 y0, f32 x1, f32 y1, f32 thickness, const Color& color)
    {
        const f32 half = thickness * 0.5f;
        const int minX = static_cast<int>(std::floor(minf(x0, x1) - half));
        const int maxX = static_cast<int>(std::ceil(maxf(x0, x1) + half));
        const int minY = static_cast<int>(std::floor(minf(y0, y1) - half));
        const int maxY = static_cast<int>(std::ceil(maxf(y0, y1) + half));
        const f32 dx = x1 - x0;
        const f32 dy = y1 - y0;
        const f32 lenSq = dx * dx + dy * dy;
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                const f32 px = static_cast<f32>(x) + 0.5f;
                const f32 py = static_cast<f32>(y) + 0.5f;
                f32 t = 0.0f;
                if (lenSq > 0.0001f) {
                    t = clampf(((px - x0) * dx + (py - y0) * dy) / lenSq, 0.0f, 1.0f);
                }
                const f32 nx = x0 + dx * t;
                const f32 ny = y0 + dy * t;
                const f32 d = std::sqrt((px - nx) * (px - nx) + (py - ny) * (py - ny));
                if (d <= half) blend(x, y, color, 1.0f);
            }
        }
    }

    void ring(f32 cx, f32 cy, f32 rx, f32 ry, f32 thickness, const Color& color)
    {
        const int x0 = static_cast<int>(std::floor(cx - rx - thickness));
        const int x1 = static_cast<int>(std::ceil(cx + rx + thickness));
        const int y0 = static_cast<int>(std::floor(cy - ry - thickness));
        const int y1 = static_cast<int>(std::ceil(cy + ry + thickness));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const f32 nx = (static_cast<f32>(x) + 0.5f - cx) / rx;
                const f32 ny = (static_cast<f32>(y) + 0.5f - cy) / ry;
                const f32 d = std::sqrt(nx * nx + ny * ny);
                const f32 t = thickness / rx;
                if (std::fabs(d - 1.0f) <= t) blend(x, y, color, 1.0f);
            }
        }
    }
};

Color shade(const Color& color, f32 factor)
{
    return Color(clampf(color.r * factor, 0.0f, 1.0f), clampf(color.g * factor, 0.0f, 1.0f),
                 clampf(color.b * factor, 0.0f, 1.0f), color.a);
}

u32 hashString(const std::string& text)
{
    u32 hash = 2166136261u;
    for (char c : text) {
        hash ^= static_cast<u32>(static_cast<unsigned char>(c));
        hash *= 16777619u;
    }
    return hash;
}

void drawSilhouette(Canvas& canvas, const CharacterDef& def, int ox, int oy, int fw, int fh,
                    int direction, int directions, f32 inflate)
{
    const f32 cx = static_cast<f32>(ox) + fw * 0.5f;
    const f32 cy = static_cast<f32>(oy) + fh * 0.53f;

    // Front and back read full width; the profile view is the narrowest.
    const f32 step = TAU / static_cast<f32>(directions);
    const f32 angle = static_cast<f32>(direction) * step;
    const f32 widthFactor = 0.74f + 0.26f * std::fabs(std::cos(angle));

    const f32 rx = fw * 0.30f * widthFactor * inflate;
    const f32 ry = fh * 0.32f * inflate;

    const bool back = direction * 2 == directions;
    const Color base = back ? shade(def.color, 0.72f) : def.color;
    const Color outline = shade(def.color, 0.45f);
    const Color fill = inflate > 1.0f ? outline : base;

    const std::string& shape = def.silhouette;
    if (shape == "triangle") {
        const f32 xs[3] = {cx, cx + rx, cx - rx};
        const f32 ys[3] = {cy - ry * 1.25f, cy + ry, cy + ry};
        canvas.fillPolygon(xs, ys, 3, fill);
    } else if (shape == "hexagon") {
        f32 xs[6], ys[6];
        for (int i = 0; i < 6; ++i) {
            const f32 a = static_cast<f32>(i) * (TAU / 6.0f) + PI / 6.0f;
            xs[i] = cx + std::cos(a) * rx;
            ys[i] = cy + std::sin(a) * ry;
        }
        canvas.fillPolygon(xs, ys, 6, fill);
    } else if (shape == "star") {
        f32 xs[10], ys[10];
        for (int i = 0; i < 10; ++i) {
            const f32 a = static_cast<f32>(i) * (TAU / 10.0f) - PI / 2.0f;
            const f32 radius = (i % 2 == 0) ? 1.0f : 0.45f;
            xs[i] = cx + std::cos(a) * rx * radius * 1.05f;
            ys[i] = cy + std::sin(a) * ry * radius * 1.05f;
        }
        canvas.fillPolygon(xs, ys, 10, fill);
    } else if (shape == "diamond") {
        const f32 xs[4] = {cx, cx + rx, cx, cx - rx};
        const f32 ys[4] = {cy - ry * 1.2f, cy, cy + ry * 1.2f, cy};
        canvas.fillPolygon(xs, ys, 4, fill);
    } else if (shape == "square") {
        canvas.fillRect(cx - rx * 0.92f, cy - ry * 0.9f, rx * 1.84f, ry * 1.8f, fill);
        canvas.fillRect(cx - rx, cy - ry * 0.55f, rx * 2.0f, ry * 1.1f, fill);
    } else if (shape == "capsule") {
        canvas.fillEllipse(cx, cy, rx * 0.82f, ry * 1.08f, fill);
        canvas.fillRect(cx - rx * 0.82f, cy - ry * 1.08f, rx * 1.64f, ry * 0.4f, fill);
    } else if (shape == "blob") {
        canvas.fillEllipse(cx, cy, rx, ry, fill);
        canvas.fillEllipse(cx - rx * 0.62f, cy - ry * 0.82f, rx * 0.32f, ry * 0.3f, fill);
        canvas.fillEllipse(cx + rx * 0.62f, cy - ry * 0.82f, rx * 0.32f, ry * 0.3f, fill);
    } else {
        canvas.fillEllipse(cx, cy, rx, ry, fill);
    }
}

void drawBackMark(Canvas& canvas, int ox, int oy, int fw, int fh, const CharacterDef& def)
{
    const f32 cx = static_cast<f32>(ox) + fw * 0.5f;
    const f32 cy = static_cast<f32>(oy) + fh * 0.53f;
    const Color accent = shade(def.color, 1.45f);
    canvas.thickLine(cx, cy - fh * 0.12f, cx, cy + fh * 0.16f, fw * 0.045f, accent);
    canvas.fillEllipse(cx, cy - fh * 0.19f, fw * 0.045f, fw * 0.045f, accent);
}

void drawIdentifierStripes(Canvas& canvas, int ox, int oy, int fw, int fh, const CharacterDef& def,
                           int count)
{
    const Color accent = shade(def.color, 1.5f);
    const f32 cx = static_cast<f32>(ox) + fw * 0.5f;
    const f32 baseY = static_cast<f32>(oy) + fh * 0.72f;
    for (int i = 0; i < count; ++i) {
        const f32 y = baseY - static_cast<f32>(i) * fh * 0.055f;
        canvas.fillRect(cx - fw * 0.10f, y, fw * 0.20f, fh * 0.022f, accent);
    }
}

void drawEyes(Canvas& canvas, f32 leftX, f32 rightX, f32 y, f32 radius, const std::string& emotion,
              const Color& dark)
{
    const Color white(0.98f, 0.98f, 0.98f, 1.0f);
    if (emotion == "happy" || emotion == "excited") {
        // Closed, smiling eyes.
        canvas.thickLine(leftX - radius, y, leftX, y - radius * 1.1f, radius * 0.9f, dark);
        canvas.thickLine(leftX, y - radius * 1.1f, leftX + radius, y, radius * 0.9f, dark);
        canvas.thickLine(rightX - radius, y, rightX, y - radius * 1.1f, radius * 0.9f, dark);
        canvas.thickLine(rightX, y - radius * 1.1f, rightX + radius, y, radius * 0.9f, dark);
        return;
    }

    f32 scale = 1.0f;
    if (emotion == "surprised" || emotion == "scared") scale = 1.35f;
    if (emotion == "sad") scale = 0.9f;

    const f32 r = radius * scale;
    canvas.fillEllipse(leftX, y, r, r * 1.15f, white);
    canvas.fillEllipse(rightX, y, r, r * 1.15f, white);
    const f32 pupil = r * 0.48f;
    canvas.fillEllipse(leftX + r * 0.1f, y + r * 0.05f, pupil, pupil * 1.1f, dark);
    canvas.fillEllipse(rightX + r * 0.1f, y + r * 0.05f, pupil, pupil * 1.1f, dark);

    if (emotion == "angry") {
        canvas.thickLine(leftX - r * 1.2f, y - r * 1.7f, leftX + r * 1.1f, y - r * 1.05f, r * 0.42f, dark);
        canvas.thickLine(rightX + r * 1.2f, y - r * 1.7f, rightX - r * 1.1f, y - r * 1.05f, r * 0.42f, dark);
    } else if (emotion == "sad") {
        canvas.thickLine(leftX - r * 1.1f, y - r * 1.9f, leftX + r * 1.0f, y - r * 1.3f, r * 0.36f, dark);
        canvas.thickLine(rightX + r * 1.1f, y - r * 1.9f, rightX - r * 1.0f, y - r * 1.3f, r * 0.36f, dark);
    }
}

void drawMouth(Canvas& canvas, f32 cx, f32 y, f32 size, const std::string& emotion,
               const Color& dark)
{
    if (emotion == "happy" || emotion == "excited") {
        // Open smile: filled lower half-ellipse.
        canvas.fillEllipse(cx, y + size * 0.2f, size * 1.15f, size * 0.95f, dark);
        canvas.fillEllipse(cx, y - size * 0.15f, size * 1.15f, size * 0.75f,
                           Color(0.0f, 0.0f, 0.0f, 0.0f));
        for (int i = 0; i < 5; ++i) {
            const f32 t = static_cast<f32>(i) / 4.0f;
            const f32 px = cx - size + t * size * 2.0f;
            const f32 py = y + std::sin(t * PI) * size * 0.55f;
            canvas.fillEllipse(px, py, size * 0.22f, size * 0.22f, dark);
        }
        return;
    }
    if (emotion == "surprised") {
        canvas.fillEllipse(cx, y, size * 0.42f, size * 0.72f, dark);
        canvas.fillEllipse(cx, y - size * 0.12f, size * 0.22f, size * 0.3f, Color(0.35f, 0.08f, 0.08f));
        return;
    }
    if (emotion == "scared") {
        canvas.fillEllipse(cx, y, size * 0.55f, size * 0.5f, dark);
        canvas.thickLine(cx - size * 0.8f, y + size * 0.9f, cx - size * 0.3f, y + size * 1.15f,
                         size * 0.16f, dark);
        return;
    }
    // normal / sad / angry: curved line.
    const bool frown = (emotion == "sad" || emotion == "angry");
    const f32 depth = frown ? -size * 0.35f : size * 0.42f;
    for (int i = 0; i < 9; ++i) {
        const f32 t = static_cast<f32>(i) / 8.0f;
        const f32 px = cx + (t - 0.5f) * size * 1.6f;
        const f32 py = y + depth * (1.0f - (2.0f * t - 1.0f) * (2.0f * t - 1.0f));
        canvas.fillEllipse(px, py, size * 0.16f, size * 0.16f, dark);
    }
}

void drawFaceLayer(Canvas& canvas, int ox, int oy, int fw, int fh, int direction, int directions,
                   const std::string& emotion, const CharacterDef& def)
{
    const f32 angle = static_cast<f32>(direction) * (TAU / static_cast<f32>(directions));
    const f32 facing = std::cos(angle);

    // Back and back-quarter views show no face: the layers stay transparent.
    if (facing < -0.35f) return;

    const Color dark(0.12f, 0.10f, 0.14f);
    const f32 cx = static_cast<f32>(ox) + fw * 0.5f;
    const f32 faceY = static_cast<f32>(oy) + fh * 0.44f;
    const f32 offset = std::sin(angle);

    const f32 eyeRadius = fw * 0.055f;
    const f32 spacing = fw * 0.145f;

    if (std::fabs(facing) < 0.45f) {
        // Profile: a single eye and a mouth pushed toward the facing side.
        const f32 eyeX = cx + offset * fw * 0.12f;
        drawEyes(canvas, eyeX - eyeRadius * 0.1f, eyeX + eyeRadius * 0.1f, faceY, eyeRadius * 0.85f,
                 emotion, dark);
        drawMouth(canvas, cx + offset * fw * 0.15f, faceY + fh * 0.14f, fw * 0.05f, emotion, dark);
        return;
    }

    const f32 shift = offset * fw * 0.06f;
    drawEyes(canvas, cx - spacing + shift, cx + spacing + shift, faceY, eyeRadius, emotion, dark);
    drawMouth(canvas, cx + shift * 1.4f, faceY + fh * 0.14f, fw * 0.055f, emotion, dark);

    // Cheeks / brows give the diagonals a different read at a glance.
    if (def.emotions.size() > 1) {
        const Color blush(0.95f, 0.55f, 0.55f, 0.45f);
        canvas.fillEllipse(cx - spacing * 1.6f + shift, faceY + fh * 0.06f, fw * 0.03f, fw * 0.02f,
                           blush);
        canvas.fillEllipse(cx + spacing * 1.6f + shift, faceY + fh * 0.06f, fw * 0.03f, fw * 0.02f,
                           blush);
    }
}

void drawWheelLayer(Canvas& canvas, int ox, int oy, int fw, int fh, const CharacterDef& def)
{
    const f32 cx = static_cast<f32>(ox) + fw * 0.5f;
    const f32 cy = static_cast<f32>(oy) + fh * 0.78f;
    const f32 rx = fw * 0.30f;
    const f32 ry = fh * 0.13f;
    const Color rim = shade(def.color, 0.35f);
    const Color hub = shade(def.color, 1.35f);
    canvas.ring(cx, cy, rx, ry, fw * 0.045f, rim);
    canvas.fillEllipse(cx, cy, fw * 0.055f, fh * 0.045f, hub);
    canvas.thickLine(cx, cy, cx - rx * 0.8f, cy - ry * 0.55f, fw * 0.03f, rim);
    canvas.thickLine(cx, cy, cx + rx * 0.8f, cy - ry * 0.55f, fw * 0.03f, rim);
    canvas.thickLine(cx, cy, cx, cy + ry * 0.9f, fw * 0.03f, rim);
}

} // namespace

bool generatePlaceholderAtlas(const CharacterDef& def, const SpriteSheet& sheet, AtlasImage& out,
                              std::string& error)
{
    if (!sheet.hasAtlas()) {
        error = "placeholder atlas requires atlas/frame metadata";
        return false;
    }
    out.width = sheet.atlasWidth;
    out.height = sheet.atlasHeight;
    out.pixels.assign(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4u, 0);
    Canvas canvas{out.pixels, out.width, out.height};

    const f32 inflateOutline = 1.06f;
    const u32 variant = hashString(def.id);

    const int directions = static_cast<int>(sheet.body.size());
    if (directions < 4 || (directions % 2) != 0) {
        error = "placeholder atlas requires an even number of body view frames";
        return false;
    }

    for (int direction = 0; direction < directions; ++direction) {
        const int index = sheet.body[static_cast<size_t>(direction)];
        const int col = index % sheet.columns;
        const int row = index / sheet.columns;
        const int ox = col * sheet.frameWidth;
        const int oy = row * sheet.frameHeight;

        // Shadow behind the silhouette for depth.
        drawSilhouette(canvas, def, ox, oy + sheet.frameHeight / 38, sheet.frameWidth,
                       sheet.frameHeight, direction, directions, 1.02f);
        drawSilhouette(canvas, def, ox, oy, sheet.frameWidth, sheet.frameHeight, direction,
                       directions, inflateOutline);
        drawSilhouette(canvas, def, ox, oy, sheet.frameWidth, sheet.frameHeight, direction,
                       directions, 1.0f);

        if (direction * 2 == directions) {
            drawBackMark(canvas, ox, oy, sheet.frameWidth, sheet.frameHeight, def);
        }
        drawIdentifierStripes(canvas, ox, oy, sheet.frameWidth, sheet.frameHeight, def,
                              static_cast<int>(variant % 4u) + 1);
    }

    for (const auto& emotion : sheet.emotions) {
        if (emotion.second.size() != static_cast<size_t>(directions)) continue;
        for (int direction = 0; direction < directions; ++direction) {
            const int index = emotion.second[static_cast<size_t>(direction)];
            if (!sheet.isValidFrame(index)) continue;
            const int col = index % sheet.columns;
            const int row = index / sheet.columns;
            drawFaceLayer(canvas, col * sheet.frameWidth, row * sheet.frameHeight,
                          sheet.frameWidth, sheet.frameHeight, direction, directions,
                          emotion.first, def);
        }
    }

    if (sheet.isValidFrame(sheet.wheelFrame)) {
        const int col = sheet.wheelFrame % sheet.columns;
        const int row = sheet.wheelFrame / sheet.columns;
        drawWheelLayer(canvas, col * sheet.frameWidth, row * sheet.frameHeight, sheet.frameWidth,
                       sheet.frameHeight, def);
    }

    return true;
}

} // namespace ok
