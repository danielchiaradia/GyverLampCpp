#include "HorizontalRainbowEffect.h"

HorizontalRainbowEffect::HorizontalRainbowEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
}

void HorizontalRainbowEffect::tick()
{
    // 20 hue units per second at 1x (was +2 per 100 ms step).
    const uint8_t hue = effectMillis() / 50;
    for (uint8_t i = 0; i < mySettings->matrixSettings.width; i++) {
        const CHSV thisColor = CHSV((hue + i * settings.scale), 255, 255);
        for (uint8_t j = 0; j < mySettings->matrixSettings.height; j++) {
            myMatrix->drawPixelXY(i, j, thisColor);
        }
    }
}
