#include "WhiteColorEffect.h"

namespace {
// Colour warmth 0..255 (0 = cold white). Formerly taken from the speed setting.
uint8_t warmth = 100;
} // namespace

WhiteColorEffect::WhiteColorEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
}

void WhiteColorEffect::tick()
{
    uint8_t centerY = max((float)round(mySettings->matrixSettings.width / 2.0f) - 1.0f, 0.0f);
    uint8_t bottomOffset = (uint8_t)(!(mySettings->matrixSettings.height & 1) && (mySettings->matrixSettings.height > 1));
    for (int16_t y = centerY; y >= 0; y--) {
        CRGB color = CHSV(
                    45,
                    map(warmth, 0, 255, 0, 170),
                    y == centerY
                    ? 255
                    : (settings.scale / 100.0f) > ((centerY + 1.0f) - (y + 1.0f)) / (centerY + 1.0f) ? 255 : 0);

        for (uint8_t x = 0; x < mySettings->matrixSettings.width; x++) {
            myMatrix->drawPixelXY(x, y, color);
            myMatrix->drawPixelXY(x, max((uint8_t)(mySettings->matrixSettings.height - 1) - (y + 1) + bottomOffset, 0), color);
        }
    }
}

void WhiteColorEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("warmth"))) {
        warmth = json[F("warmth")];
    }
}

void WhiteColorEffect::writeSettings(JsonObject &json)
{
    json[F("warmth")] = warmth;
}
