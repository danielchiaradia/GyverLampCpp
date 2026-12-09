#include "FirefliesEffect.h"
#include "AmbientUtil.h"

using namespace ambient;

namespace {

// Wandering: cruising speed (px/s), how quickly a fly follows its noise
// heading, and how fast the heading noise evolves (inoise8 units/s).
const float kSpeed = 0.5f;
const float kSteerEase = 0.8f;
const float kHeadingRate = 18.0f;
// Vertical speed relative to horizontal; fireflies mostly drift sideways.
const float kVerticalScale = 0.6f;
// Push back from the top and bottom edge within this many pixels.
const float kEdgeZone = 1.5f;
const float kEdgePush = 0.8f;

// Blink cycle, seconds.
const float kDarkMin = 1.5f;
const float kDarkMax = 6.0f;
const float kRiseTime = 0.6f;
const float kGlowMin = 0.3f;
const float kGlowMax = 1.2f;
const float kFadeTime = 1.2f;

// Glow: a bright core and a wide faint halo for the diffuser.
const float kCoreRadius = 1.3f;
const float kHaloRadius = 2.6f;
const float kHaloStrength = 0.18f;

// Night background from the bottom row (grass) to the top row (sky).
const FColor kGrass(3.0f, 9.0f, 3.0f);
const FColor kSky(1.0f, 2.0f, 8.0f);

} // namespace

FirefliesEffect::FirefliesEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Fireflies");
    settings.scale = 50;
    settings.brightness = 120;
}

void FirefliesEffect::setup()
{
    const float width = mySettings->matrixSettings.width;
    const float height = mySettings->matrixSettings.height;
    activeFlies = flyCount;
    for (uint8_t i = 0; i < activeFlies; ++i) {
        Fly &fly = flies[i];
        fly.x = randomFloat(0.0f, width);
        fly.y = randomFloat(1.0f, height - 2.0f);
        fly.vx = 0.0f;
        fly.vy = 0.0f;
        fly.tintR = randomFloat(0.8f, 1.1f);
        fly.tintG = randomFloat(0.85f, 1.0f);
        fly.seed = random16();
        fly.phase = Phase::Dark;
        // Stagger the first blinks.
        fly.duration = randomFloat(0.2f, kDarkMax);
        fly.timer = fly.duration;
    }
}

void FirefliesEffect::nextPhase(Fly &fly)
{
    switch (fly.phase) {
    case Phase::Dark:
        fly.phase = Phase::Rising;
        fly.duration = kRiseTime;
        break;
    case Phase::Rising:
        fly.phase = Phase::Glowing;
        fly.duration = randomFloat(kGlowMin, kGlowMax);
        break;
    case Phase::Glowing:
        fly.phase = Phase::Fading;
        fly.duration = kFadeTime;
        break;
    case Phase::Fading:
        fly.phase = Phase::Dark;
        fly.duration = randomFloat(kDarkMin, kDarkMax);
        break;
    }
    fly.timer += fly.duration;
}

float FirefliesEffect::intensity(const Fly &fly) const
{
    const float progress = 1.0f - fly.timer / fly.duration;
    switch (fly.phase) {
    case Phase::Rising:
        return smoothstep(0.0f, 1.0f, progress);
    case Phase::Glowing:
        return 1.0f;
    case Phase::Fading: {
        const float left = 1.0f - progress;
        return left * left;
    }
    default:
        return 0.0f;
    }
}

void FirefliesEffect::activate()
{
    setup();
}

void FirefliesEffect::tick()
{
    if (activeFlies != flyCount) {
        setup();
    }

    const float dt = min(effectDelta(), 0.2f);
    const uint8_t widthPx = mySettings->matrixSettings.width;
    const uint8_t heightPx = mySettings->matrixSettings.height;
    const float width = widthPx;
    const float top = heightPx - 1.0f;
    noiseTime = wrapAdd(noiseTime, kHeadingRate * dt, 65536.0f);

    for (uint8_t i = 0; i < activeFlies; ++i) {
        Fly &fly = flies[i];

        // Heading from smooth noise; two turns over the noise range so flies
        // also loop around now and then.
        const float heading = inoise8(static_cast<uint16_t>(noiseTime), fly.seed) / 255.0f * 2.0f * kTwoPi;
        float targetVx = cosf(heading) * kSpeed;
        float targetVy = sinf(heading) * kSpeed * kVerticalScale;
        if (fly.y < kEdgeZone) {
            targetVy += kEdgePush * (kEdgeZone - fly.y);
        } else if (fly.y > top - kEdgeZone) {
            targetVy -= kEdgePush * (fly.y - (top - kEdgeZone));
        }
        fly.vx += (targetVx - fly.vx) * kSteerEase * dt;
        fly.vy += (targetVy - fly.vy) * kSteerEase * dt;

        fly.x = wrapAdd(fly.x, fly.vx * dt, width);
        fly.y = constrain(fly.y + fly.vy * dt, 0.0f, top);

        fly.timer -= dt;
        while (fly.timer <= 0.0f) {
            nextPhase(fly);
        }
    }

    for (uint8_t y = 0; y < heightPx; ++y) {
        const FColor background = lerp(kGrass, kSky, smoothstep(0.0f, top * 0.6f, y));
        for (uint8_t x = 0; x < widthPx; ++x) {
            setPixel(x, y, background);
        }
    }

    const FColor base{CRGB(color)};
    for (uint8_t i = 0; i < activeFlies; ++i) {
        const Fly &fly = flies[i];
        const float light = intensity(fly);
        if (light <= 0.0f) {
            continue;
        }
        const FColor glow = FColor(base.r * fly.tintR, base.g * fly.tintG, base.b) * light;
        addGlow(fly.x, fly.y, kHaloRadius, glow * kHaloStrength);
        addGlow(fly.x, fly.y, kCoreRadius, glow);
    }
}

void FirefliesEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("count"))) {
        flyCount = constrain(json[F("count")].as<uint8_t>(), 3, kMaxFlies);
    }
    if (json.containsKey(F("color"))) {
        color = readColor(json[F("color")], color);
    }
}

void FirefliesEffect::writeSettings(JsonObject &json)
{
    json[F("count")] = flyCount;
    json[F("color")] = color;
}
