#include "TwilightEffect.h"

using namespace ambient;

namespace {

// One full dusk-night-dawn cycle at speed 1x, seconds.
const float kCyclePeriod = 180.0f;

// Sky gradients, bottom (horizon) to top, for each keyframe of the cycle.
// The cycle runs through them in order and wraps from the last to the first.
const uint8_t kKeyframes = 4;
const uint8_t kStops = 4;
const uint8_t kNightKeyframe = 2;
const FColor kSkies[kKeyframes][kStops] = {
    // Dusk
    { FColor(255, 96, 16), FColor(210, 60, 70), FColor(90, 30, 110), FColor(16, 16, 60) },
    // Late dusk
    { FColor(150, 30, 12), FColor(90, 16, 60), FColor(30, 12, 70), FColor(6, 6, 30) },
    // Night
    { FColor(8, 8, 26), FColor(5, 6, 22), FColor(3, 4, 18), FColor(2, 3, 14) },
    // Dawn
    { FColor(255, 150, 50), FColor(240, 130, 110), FColor(130, 120, 190), FColor(50, 90, 170) },
};

// Clouds: noise circle radius (cells), vertical squash (wide, flat clouds),
// drift (cells per second) and turn around the rod (turns per second).
const float kCloudRadius = 0.7f;
const float kCloudSquash = 2.0f;
const float kCloudDrift = 0.03f;
const float kCloudRotation = 0.01f;
// Most cloud opacity, and how much brighter than the horizon the lit
// underside of a cloud is.
const float kCloudOpacity = 0.55f;
const float kCloudLight = 1.15f;
const FColor kCloudAmbient(4, 4, 8);

// Stars sit in the upper part of the sky and twinkle softly.
const float kStarArea = 0.4f;
const float kStarMinPeriod = 3.0f;
const float kStarMaxPeriod = 7.0f;
const float kStarRadius = 1.2f;
const FColor kStarColor(140, 140, 170);

} // namespace

TwilightEffect::TwilightEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Twilight Sky");
    settings.scale = 100;
    settings.brightness = 120;
}

void TwilightEffect::placeStar(Star &star)
{
    const uint8_t height = mySettings->matrixSettings.height;
    star.x = random8(mySettings->matrixSettings.width);
    star.y = random8(static_cast<uint8_t>(height * kStarArea), height);
    star.period = randomFloat(kStarMinPeriod, kStarMaxPeriod);
}

void TwilightEffect::activate()
{
    for (Star &star : stars) {
        placeStar(star);
        star.phase = randomFloat(0.0f, 1.0f);
    }
}

void TwilightEffect::tick()
{
    const float dt = min(effectDelta(), 0.2f);
    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;

    if (cycle) {
        cyclePhase = wrapAdd(cyclePhase, dt / kCyclePeriod);
    } else {
        cyclePhase = stage / 256.0f;
    }
    cloudDrift += toFixed(kCloudDrift * dt);
    rotation = wrapAdd(rotation, kCloudRotation * dt);

    // Blend the two neighbouring keyframes, lingering near each one.
    const float position = cyclePhase * kKeyframes;
    const uint8_t from = static_cast<uint8_t>(position) % kKeyframes;
    const uint8_t to = (from + 1) % kKeyframes;
    const float blend = smoothstep(0.0f, 1.0f, position - floorf(position));
    FColor sky[kStops];
    for (uint8_t i = 0; i < kStops; ++i) {
        sky[i] = lerp(kSkies[from][i], kSkies[to][i], blend);
    }
    const float night = from == kNightKeyframe ? 1.0f - blend : (to == kNightKeyframe ? blend : 0.0f);

    // Clouds are lit from below by the horizon.
    const FColor cloudColor = sky[0] * kCloudLight + kCloudAmbient;
    const float cover = settings.scale / 255.0f;
    const float threshold = 0.75f - cover * 0.5f;

    cloudNoise.prepare(kCloudRadius, rotation);
    const float zPitch = cloudNoise.pitch() * kCloudSquash;

    for (uint8_t y = 0; y < height; ++y) {
        const float t = y / static_cast<float>(max(1, height - 1));
        const FColor skyRow = gradient(sky, kStops, t);
        // Thin the clouds right at the horizon.
        const float rowOpacity = kCloudOpacity * smoothstep(0.0f, 2.5f, y);
        for (uint8_t x = 0; x < width; ++x) {
            const float n = cloudNoise.sample(x, cloudDrift, 0x2000000, 0x600000 + toFixed(y * zPitch));
            const float cloud = smoothstep(threshold, threshold + 0.25f, n) * rowOpacity;
            setPixel(x, y, lerp(skyRow, cloudColor, cloud));
        }
    }

    for (Star &star : stars) {
        star.phase += dt / star.period;
        if (star.phase >= 1.0f) {
            star.phase -= floorf(star.phase);
            // Move stars only while nobody can see them.
            if (night <= 0.0f) {
                placeStar(star);
            }
        }
        if (night <= 0.0f) {
            continue;
        }
        const float n = cloudNoise.sample(star.x, cloudDrift, 0x2000000, 0x600000 + toFixed(star.y * zPitch));
        const float clear = 1.0f - smoothstep(threshold, threshold + 0.25f, n);
        const float twinkle = 0.55f + 0.45f * sinf(kTwoPi * star.phase);
        addGlow(star.x, star.y, kStarRadius, kStarColor * (night * twinkle * clear));
    }
}

void TwilightEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("cycle"))) {
        cycle = json[F("cycle")].as<bool>();
    }
    if (json.containsKey(F("stage"))) {
        stage = json[F("stage")].as<uint8_t>();
    }
}

void TwilightEffect::writeSettings(JsonObject &json)
{
    json[F("cycle")] = cycle;
    json[F("stage")] = stage;
}
