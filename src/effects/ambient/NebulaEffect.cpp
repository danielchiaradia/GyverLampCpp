#include "NebulaEffect.h"

using namespace ambient;

namespace {

// Cloud feature size: noise circle radius (cells) at scale 0 and 255.
// A larger radius gives more, smaller clouds.
const float kMaxRadius = 1.4f;
const float kMinRadius = 0.4f;
// Warp field size relative to the clouds, and how far it bends them (cells).
const float kWarpSize = 0.7f;
const float kWarpAmount = 1.2f;
// Drift speeds, cells per second.
const float kWarpDrift = 0.03f;
const float kPinkDrift = 0.05f;
const float kTealDrift = 0.04f;
// Slow turn around the rod, turns per second.
const float kRotation = 0.006f;
// Cloud density contrast.
const float kDensityFloor = 0.3f;
const float kDensityRange = 0.55f;

// Colours. Hues swing by ±kHueSwing over kHuePeriod seconds.
const uint8_t kPinkHue = 222;
const uint8_t kTealHue = 136;
const float kHueSwing = 14.0f;
const float kHuePeriod = 90.0f;
const FColor kSpace(3.0f, 1.0f, 10.0f);

// Stars twinkle over a random period; visible in the first half of it.
const float kStarMinPeriod = 4.0f;
const float kStarMaxPeriod = 9.0f;
const float kStarRadius = 1.2f;
const FColor kStarColor(150.0f, 160.0f, 230.0f);

} // namespace

NebulaEffect::NebulaEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Nebula");
    settings.scale = 100;
    settings.brightness = 120;
}

void NebulaEffect::placeStar(Star &star)
{
    star.x = random8(mySettings->matrixSettings.width);
    star.y = random8(mySettings->matrixSettings.height);
    star.period = randomFloat(kStarMinPeriod, kStarMaxPeriod);
}

void NebulaEffect::activate()
{
    for (Star &star : stars) {
        placeStar(star);
        star.phase = randomFloat(0.0f, 1.0f);
    }
}

void NebulaEffect::tick()
{
    const float dt = min(effectDelta(), 0.2f);
    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;

    warpDrift += toFixed(kWarpDrift * dt);
    pinkDrift += toFixed(kPinkDrift * dt);
    tealDrift += toFixed(kTealDrift * dt);
    rotation = wrapAdd(rotation, kRotation * dt);
    hueDrift = wrapAdd(hueDrift, dt / kHuePeriod);

    const float radius = lerp(kMaxRadius, kMinRadius, settings.scale / 255.0f);
    warpNoise.prepare(radius * kWarpSize, rotation);
    cloudNoise.prepare(radius, rotation);

    const float swing = sinf(kTwoPi * hueDrift);
    const FColor pink{CRGB(CHSV(kPinkHue + static_cast<int8_t>(kHueSwing * swing), 220, 210))};
    const FColor teal{CRGB(CHSV(kTealHue - static_cast<int8_t>(kHueSwing * swing), 230, 170))};

    // Cloud densities at a pixel, 0..1 each.
    auto clouds = [&](uint8_t x, uint8_t y, float &pinkDensity, float &tealDensity) {
        const float warp = warpNoise.sample(x, warpDrift, 0x500000, 0x200000 + toFixed(y * warpNoise.pitch())) - 0.5f;
        const uint32_t offset = toFixed(warp * kWarpAmount);
        const uint32_t z = toFixed(y * cloudNoise.pitch());
        const float d1 = clamp01((cloudNoise.sample(x, pinkDrift + offset, 0x100000, z + offset) - kDensityFloor) / kDensityRange);
        const float d2 = clamp01((cloudNoise.sample(x, 0x700000 - offset, tealDrift, 0x4000000 + z - offset) - kDensityFloor) / kDensityRange);
        pinkDensity = d1 * d1;
        tealDensity = d2 * d2;
    };

    for (uint8_t y = 0; y < height; ++y) {
        for (uint8_t x = 0; x < width; ++x) {
            float d1;
            float d2;
            clouds(x, y, d1, d2);
            setPixel(x, y, kSpace + pink * d1 + teal * d2);
        }
    }

    for (uint8_t i = 0; i < starCount; ++i) {
        Star &star = stars[i];
        star.phase += dt / star.period;
        if (star.phase >= 1.0f) {
            star.phase -= floorf(star.phase);
            placeStar(star);
        }
        if (star.phase >= 0.5f) {
            continue;
        }
        float d1;
        float d2;
        clouds(star.x, star.y, d1, d2);
        const float twinkle = sinf(kTwoPi * star.phase);
        addGlow(star.x, star.y, kStarRadius, kStarColor * (twinkle * twinkle * (1.0f - clamp01(d1 + d2))));
    }
}

void NebulaEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("stars"))) {
        starCount = min(json[F("stars")].as<uint8_t>(), static_cast<uint8_t>(kMaxStars));
    }
}

void NebulaEffect::writeSettings(JsonObject &json)
{
    json[F("stars")] = starCount;
}
