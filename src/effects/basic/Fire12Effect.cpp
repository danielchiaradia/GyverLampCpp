#include "Fire12Effect.h"

namespace {

uint8_t cooling = 70;
uint8_t sparking = 130;
uint8_t fireSmoothing = 80;

// Colour like Fire: scale is the hue (scale * 2.55), hotter cells shift up
// to kHotHueShift towards yellow. Off: scale picks a palette.
bool fireHue = true;
const uint8_t kHotHueShift = 25;

uint8_t fireBase = 3;
uint8_t** noise3d = nullptr;

}

Fire12Effect::Fire12Effect(const String &id)
    : Effect(id)
{

}

void Fire12Effect::activate()
{
    random16_add_entropy(random(256));
    fireBase = mySettings->matrixSettings.height / 6 + 1;

    noise3d = new uint8_t*[mySettings->matrixSettings.width]();
    for (uint8_t i = 0; i < mySettings->matrixSettings.width; ++i) {
        noise3d[i] = new uint8_t[mySettings->matrixSettings.height];
    }
}

void Fire12Effect::deactivate()
{
    for (uint8_t i = 0; i < mySettings->matrixSettings.width; i++) {
        delete[] noise3d[i];
    }
    delete[] noise3d;
}

void Fire12Effect::tick()
{
    // Loop for each column individually
    for (int x = 0; x < mySettings->matrixSettings.width; x++) {
        // Step 1.  Cool down every cell a little
        for (int i = 0; i < mySettings->matrixSettings.height; i++) {
            noise3d[x][i] = qsub8(noise3d[x][i],
                                  random(0, ((cooling * 10) / mySettings->matrixSettings.height) + 2));
        }
        // Step 2.  Heat from each cell drifts 'up' and diffuses a little
        for (int k = mySettings->matrixSettings.height; k > 1; k--) {
            noise3d[x][myMatrix->wrapY(k)] = (noise3d[x][k - 1] + noise3d[x][myMatrix->wrapY(k - 2)] + noise3d[x][myMatrix->wrapY(k - 2)]) / 3;
        }
        // Step 3.  Randomly ignite new 'sparks' of heat near the bottom
        if (random8() < sparking) {
            int j = random(fireBase);
            noise3d[x][j] = qadd8(noise3d[x][j], random(160, 255));
        }
        // Step 4.  Map from heat cells to LED colors
        for (int y = 0; y < mySettings->matrixSettings.height; y++) {
            // Average data between neighbouring pixels
            const uint8_t heat = (noise3d[x][y] * 0.7f) + (noise3d[myMatrix->wrapX(x + 1)][y] * 0.3f);
            CRGB color;
            if (fireHue) {
                const uint8_t hue = static_cast<uint8_t>(static_cast<uint16_t>(settings.scale * 2.55f));
                color = CHSV(hue + scale8(heat, kHotHueShift), 255, heat);
            } else if (settings.scale > 50) {
                color = ColorFromPalette(*myMatrix->GetFirePalette((settings.scale - 50) * 2), heat);
            } else {
                color = ColorFromPalette(*myMatrix->GetColorPalette(settings.scale * 2), heat);
            }
            // Blend new data with previous frame.
            myMatrix->blendPixelXY(x, y, color, fireSmoothing);
        }
    }
}

void Fire12Effect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("cooling"))) {
        cooling = json[F("cooling")];
    }
    if (json.containsKey(F("sparking"))) {
        sparking = json[F("sparking")];
    }
    if (json.containsKey(F("smoothing"))) {
        fireSmoothing = json[F("smoothing")];
    }
    if (json.containsKey(F("fireHue"))) {
        fireHue = json[F("fireHue")];
    }
}

void Fire12Effect::writeSettings(JsonObject &json)
{
    json[F("cooling")] = cooling;
    json[F("sparking")] = sparking;
    json[F("smoothing")] = fireSmoothing;
    json[F("fireHue")] = fireHue;
}
