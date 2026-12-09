#include "ColorsEffect.h"

ColorsEffect::ColorsEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
}

void ColorsEffect::tick()
{
    // scale hue units per 112 ms at 1x (was +scale per 112 ms step).
    const uint8_t hue = effectMillis() * settings.scale / 112;
    myMatrix->fill(CHSV(hue, 255, 255));
}
