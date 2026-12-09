#pragma once
#include "effects/Effect.h"
#include <vector>

// Helpers for smooth, ambient effects on a matrix wrapped around a rod:
// x is periodic, so everything here wraps around column 0 / width - 1.
namespace ambient {

const float kTwoPi = 6.28318531f;

inline float clamp01(float value)
{
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

inline float lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

// 0 at edge0, 1 at edge1, smooth in between. edge0 may be above edge1.
inline float smoothstep(float edge0, float edge1, float value)
{
    const float t = clamp01((value - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

inline float randomFloat(float from, float to)
{
    return from + (to - from) * (random(10001) / 10000.0f);
}

// Adds delta to an accumulator and keeps it in [0, period).
inline float wrapAdd(float value, float delta, float period = 1.0f)
{
    value = fmodf(value + delta, period);
    return value < 0.0f ? value + period : value;
}

// Horizontal offset from b to a the short way around the rod.
inline float wrapDx(float a, float b, float width)
{
    float d = a - b;
    if (d > width / 2) {
        d -= width;
    } else if (d < -width / 2) {
        d += width;
    }
    return d;
}

inline uint8_t wrapColumn(int x, int width)
{
    x %= width;
    return static_cast<uint8_t>(x < 0 ? x + width : x);
}

// A colour setting: a 0xRRGGBB number, or {r, g, b} as the web UI sends it.
inline uint32_t readColor(const JsonVariant &color, uint32_t fallback)
{
    if (color.is<uint32_t>()) {
        return color.as<uint32_t>();
    }
    if (color.is<JsonObject>()) {
        return color["r"].as<uint8_t>() << 16 |
               color["g"].as<uint8_t>() << 8 |
               color["b"].as<uint8_t>();
    }
    return fallback;
}

// Colour with float channels (0..255), for mixing before the final write.
struct FColor {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;

    FColor() = default;
    FColor(float red, float green, float blue) : r(red), g(green), b(blue) {}
    explicit FColor(const CRGB &c) : r(c.r), g(c.g), b(c.b) {}

    FColor operator+(const FColor &o) const { return FColor(r + o.r, g + o.g, b + o.b); }
    FColor operator*(float f) const { return FColor(r * f, g * f, b * f); }
    FColor &operator+=(const FColor &o) { r += o.r; g += o.g; b += o.b; return *this; }

    CRGB toCRGB() const
    {
        return CRGB(toByte(r), toByte(g), toByte(b));
    }

    static uint8_t toByte(float v)
    {
        return v <= 0.0f ? 0 : (v >= 255.0f ? 255 : static_cast<uint8_t>(v + 0.5f));
    }
};

inline FColor lerp(const FColor &a, const FColor &b, float t)
{
    return FColor(lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t));
}

// Colour from evenly spaced stops; t in 0..1.
inline FColor gradient(const FColor *stops, uint8_t count, float t)
{
    const float pos = clamp01(t) * (count - 1);
    const uint8_t index = min(static_cast<uint8_t>(pos), static_cast<uint8_t>(count - 2));
    return lerp(stops[index], stops[index + 1], pos - index);
}

inline void setPixel(uint8_t x, uint8_t y, const FColor &color)
{
    myMatrix->drawPixelXY(x, y, color.toCRGB());
}

// Adds a soft round dot centred at (cx, cy), kernel (1 - d²/r²)².
// Wraps around the rod, clipped at the top and bottom.
inline void addGlow(float cx, float cy, float radius, const FColor &color)
{
    const int width = mySettings->matrixSettings.width;
    const int height = mySettings->matrixSettings.height;
    const float r2 = radius * radius;
    const int y0 = max(0, static_cast<int>(floorf(cy - radius)));
    const int y1 = min(height - 1, static_cast<int>(ceilf(cy + radius)));
    const int x0 = static_cast<int>(floorf(cx - radius));
    const int x1 = static_cast<int>(ceilf(cx + radius));

    for (int y = y0; y <= y1; ++y) {
        const float dy = y - cy;
        for (int x = x0; x <= x1; ++x) {
            const float dx = x - cx;
            const float d2 = dx * dx + dy * dy;
            if (d2 >= r2) {
                continue;
            }
            float g = 1.0f - d2 / r2;
            g *= g;
            myMatrix->tintPixelXY(wrapColumn(x, width), y, (color * g).toCRGB());
        }
    }
}

// 16.16 fixed point, the coordinate format of inoise16 (1.0 = one noise cell).
inline uint32_t toFixed(float value)
{
    return static_cast<uint32_t>(static_cast<int32_t>(value * 65536.0f));
}

// Seamless noise around the rod. Column x is a point on a circle of the given
// radius (in noise cells) around (cx, cy); z runs along the rod. Moving the
// circle centre morphs the image, changing the angle offset turns it.
class CylinderNoise
{
public:
    // Once per frame. angle is in turns (0..1).
    void prepare(float radius, float angle = 0.0f)
    {
        const uint8_t width = mySettings->matrixSettings.width;
        cosTable.resize(width);
        sinTable.resize(width);
        for (uint8_t x = 0; x < width; ++x) {
            const float theta = kTwoPi * (x / static_cast<float>(width) + angle);
            cosTable[x] = static_cast<int32_t>(radius * cosf(theta) * 65536.0f);
            sinTable[x] = static_cast<int32_t>(radius * sinf(theta) * 65536.0f);
        }
        // Noise cells per pixel around the rod, to keep features round along z.
        pixelPitch = kTwoPi * radius / width;
    }

    // Noise at column x, normalized to about 0..1.
    float sample(uint8_t x, uint32_t cx, uint32_t cy, uint32_t z) const
    {
        const uint16_t raw = inoise16(cx + cosTable[x], cy + sinTable[x], z);
        // inoise16 rarely leaves ~20%..80% of its range.
        return clamp01((raw / 65535.0f - 0.2f) * (1.0f / 0.6f));
    }

    // Noise cells per pixel around the rod, from the last prepare().
    float pitch() const
    {
        return pixelPitch;
    }

private:
    std::vector<int32_t> cosTable;
    std::vector<int32_t> sinTable;
    float pixelPitch = 0.0f;
};

} // namespace ambient
