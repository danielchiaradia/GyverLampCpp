#include "DiagonalRainbowEffect.h"

DiagonalRainbowEffect::DiagonalRainbowEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
}

void DiagonalRainbowEffect::tick()
{
    // 20 hue units per second at 1x (was +2 per 100 ms step).
    const uint8_t hue = effectMillis() / 50;
    for (uint8_t x = 0; x < mySettings->matrixSettings.width; x++) {
        const CHSV thisColor = CHSV((hue + x * settings.scale), 255, 255);
        for (uint8_t y = 0; y < mySettings->matrixSettings.height; y++) {
            myMatrix->drawPixelXY((x + y) % mySettings->matrixSettings.width, y, thisColor);
        }
    }
}
