#include "NorthernLightsEffect.h"

using namespace ambient;

namespace {

// Fold density: noise circle radius (cells) at scale 0 and 255.
const float kMinFoldRadius = 0.5f;
const float kMaxFoldRadius = 2.0f;
// Sizes of the other fields relative to the folds.
const float kAmplitudeSize = 0.5f;
const float kEdgeSize = 0.6f;
const float kRaySize = 2.0f;
// Drift speeds (cells per second) and turn around the rod (turns per second).
const float kFoldDrift = 0.08f;
const float kAmplitudeDrift = 0.04f;
const float kEdgeDrift = 0.05f;
const float kRayRise = 0.25f;
const float kRotation = 0.015f;
// Fold sharpness: ridge^kFoldPower.
const float kFoldPower = 2.0f;
// Lower edge between these fractions of the height.
const float kEdgeLow = 0.12f;
const float kEdgeHigh = 0.4f;
// Fall-off below the edge (per px) and fade length above it (fraction of height).
const float kBelowFalloff = 1.2f;
const float kAboveFade = 0.45f;
// Rays: vertical streaks, mostly stretched along the rod.
const float kRayStretch = 0.25f;
const float kRayDepth = 0.4f;
// Colour runs from the edge over this fraction of the height.
const float kColorSpan = 0.6f;

// Colour stops as hue, saturation (shifted by the hue setting).
const uint8_t kStopHue[] = { 96, 124, 196 };
const uint8_t kStopSat[] = { 230, 255, 210 };

const FColor kNightLow(1, 3, 10);
const FColor kNightHigh(0, 1, 6);

} // namespace

NorthernLightsEffect::NorthernLightsEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Aurora");
    settings.scale = 100;
    settings.brightness = 120;
}

void NorthernLightsEffect::tick()
{
    const float dt = min(effectDelta(), 0.2f);
    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;

    foldDrift += toFixed(kFoldDrift * dt);
    amplitudeDrift += toFixed(kAmplitudeDrift * dt);
    edgeDrift += toFixed(kEdgeDrift * dt);
    rayRise += toFixed(kRayRise * dt);
    rotation = wrapAdd(rotation, kRotation * dt);

    const float radius = lerp(kMinFoldRadius, kMaxFoldRadius, settings.scale / 255.0f);
    foldNoise.prepare(radius, rotation);
    amplitudeNoise.prepare(radius * kAmplitudeSize, rotation);
    edgeNoise.prepare(radius * kEdgeSize, rotation);
    rayNoise.prepare(radius * kRaySize, rotation);

    // Per column: curtain strength and lower edge height.
    strength.resize(width);
    edge.resize(width);
    for (uint8_t x = 0; x < width; ++x) {
        const float fold = 1.0f - fabsf(2.0f * foldNoise.sample(x, foldDrift, 0x100000, 0x100000) - 1.0f);
        const float amplitude = smoothstep(0.25f, 0.7f, amplitudeNoise.sample(x, 0x900000, amplitudeDrift, 0x300000));
        strength[x] = clamp01(powf(fold, kFoldPower) * (0.3f + 0.9f * amplitude));
        const float e = edgeNoise.sample(x, edgeDrift, 0x500000, 0x700000);
        edge[x] = height * lerp(kEdgeLow, kEdgeHigh, e);
    }

    FColor stops[3];
    for (uint8_t i = 0; i < 3; ++i) {
        stops[i] = FColor(CRGB(CHSV(kStopHue[i] + hue, kStopSat[i], 255)));
    }

    const float fadeLength = height * kAboveFade;
    const float colorSpan = height * kColorSpan;
    const float rayPitch = rayNoise.pitch() * kRayStretch;

    for (uint8_t y = 0; y < height; ++y) {
        const FColor night = lerp(kNightLow, kNightHigh, y / static_cast<float>(max(1, height - 1)));
        for (uint8_t x = 0; x < width; ++x) {
            const float d = y - edge[x];
            const float profile = d < 0.0f ? expf(d * kBelowFalloff) : expf(-d / fadeLength);
            const float light = strength[x] * profile;
            if (light < 0.004f) {
                setPixel(x, y, night);
                continue;
            }
            // Rays drift up the curtain. z decreases with time so they rise.
            const float ray = rayNoise.sample(x, 0xB00000, 0x200000, toFixed(y * rayPitch) - rayRise);
            const float shimmer = 1.0f - kRayDepth + kRayDepth * ray;
            const FColor color = gradient(stops, 3, d / colorSpan);
            setPixel(x, y, night + color * (light * shimmer));
        }
    }
}

void NorthernLightsEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("hue"))) {
        hue = json[F("hue")].as<uint8_t>();
    }
}

void NorthernLightsEffect::writeSettings(JsonObject &json)
{
    json[F("hue")] = hue;
}
