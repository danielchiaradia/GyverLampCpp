#include "VerticalRainbowEffect.h"

VerticalRainbowEffect::VerticalRainbowEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
}

void VerticalRainbowEffect::tick()
{
    // 20 hue units per second at 1x (was +2 per 100 ms step).
    const uint8_t hue = effectMillis() / 50;
    for (uint8_t j = 0; j < mySettings->matrixSettings.height; j++) {
        const CHSV thisColor = CHSV((hue + j * settings.scale), 255, 255);
        for (uint8_t i = 0; i < mySettings->matrixSettings.width; i++) {
            myMatrix->drawPixelXY(i, j, thisColor);
        }
    }
}
