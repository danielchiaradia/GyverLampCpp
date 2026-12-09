#include "HelixEffect.h"
#include "AmbientUtil.h"

using namespace ambient;

namespace {

// Band turns per second around the rod; makes the bands climb.
const float kRotation = 0.08f;
// Shortest and longest vertical period of a band at scale 0 and 255, px.
const float kMinPitch = 6.0f;
const float kMaxPitch = 40.0f;
// The pitch breathes by ±kBreathAmount over kBreathPeriod seconds.
const float kBreathPeriod = 45.0f;
const float kBreathAmount = 0.25f;
// Hue drift (of 256) per second, and hue distance between the two colours.
const float kHueDrift = 1.5f;
const uint8_t kHueSpread = 80;
// Width of the blend between the two colours (0.5 = pure cosine).
const float kSoftness = 0.4f;

} // namespace

HelixEffect::HelixEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Helix");
    settings.scale = 100;
    settings.brightness = 100;
}

void HelixEffect::tick()
{
    const float dt = effectDelta();
    rotation = wrapAdd(rotation, kRotation * dt);
    breath = wrapAdd(breath, dt / kBreathPeriod);
    hue = wrapAdd(hue, kHueDrift * dt, 256.0f);

    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;
    const float pitch = lerp(kMinPitch, kMaxPitch, settings.scale / 255.0f) *
                        (1.0f + kBreathAmount * sinf(kTwoPi * breath));
    const float invPitch = 1.0f / pitch;
    const float bandsPerColumn = static_cast<float>(bands) / width;

    // Blend between neighbouring integer hues for a smooth drift.
    const uint8_t baseHue = static_cast<uint8_t>(hue);
    const float hueFrac = hue - floorf(hue);
    const FColor first = lerp(FColor(CRGB(CHSV(baseHue, saturation, 255))),
                              FColor(CRGB(CHSV(baseHue + 1, saturation, 255))), hueFrac);
    const FColor second = lerp(FColor(CRGB(CHSV(baseHue + kHueSpread, saturation, 255))),
                               FColor(CRGB(CHSV(baseHue + kHueSpread + 1, saturation, 255))), hueFrac);

    for (uint8_t y = 0; y < height; ++y) {
        const float rowPhase = y * invPitch - rotation;
        for (uint8_t x = 0; x < width; ++x) {
            const float v = 0.5f + 0.5f * cosf(kTwoPi * (x * bandsPerColumn + rowPhase));
            setPixel(x, y, lerp(first, second, smoothstep(0.5f - kSoftness, 0.5f + kSoftness, v)));
        }
    }
}

void HelixEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("bands"))) {
        bands = constrain(json[F("bands")].as<uint8_t>(), 1, 4);
    }
    if (json.containsKey(F("sat"))) {
        saturation = json[F("sat")].as<uint8_t>();
    }
}

void HelixEffect::writeSettings(JsonObject &json)
{
    json[F("bands")] = bands;
    json[F("sat")] = saturation;
}
