#include "LavaLampEffect.h"

namespace {

// --- Physics (pixels, virtual seconds; tuned for a 16 px tall matrix) ---
// Upward acceleration per unit of temperature above neutral (0.5).
const float kBuoyancy = 2.4f;
// Viscous drag: fraction of velocity lost per second.
const float kDrag = 1.0f;
// Fastest vertical speed. A rise takes about 20 s at 1x.
const float kMaxRise = 0.7f;
// Heating while resting in the pool, cooling everywhere else (per second).
const float kHeatRate = 0.05f;
const float kCoolRate = 0.005f;
// Cooling is this many times stronger near the top.
const float kTopCooling = 12.0f;
const float kTopZone = 1.5f;
// A blob in the pool sticks to it until this hot (randomized per cycle).
const float kReleaseTemp = 0.85f;
// Horizontal wander around the rod, px/s, and how quickly it is followed.
const float kWander = 0.15f;
const float kWanderEase = 0.5f;
const float kMaxSideways = 0.4f;
// Sideways push between blobs that overlap closely.
const float kRepel = 0.3f;
// Longest physics step; longer frames are split (high speed settings).
const float kMaxStep = 0.05f;

// --- Rendering ---
// Wax pool on the heater: field strength kPool / (y + 1)^2.
const float kPool = 2.0f;
// Light comes from the bottom: the top row gets (1 - kLightFalloff).
const float kLightFalloff = 0.45f;
// Vertical elongation of a blob moving at full speed.
const float kStretch = 0.35f;
// Blob kernel (1 - d²/(2r)²)², normalized so the edge (d = r) is at 1.
const float kKernelNorm = 1.0f / 0.5625f;

const uint8_t kMaxBlobs = 8;

struct Blob {
    float x;
    float y;
    float vx;
    float vy;
    float temp;
    float size;     // radius factor around the base radius
    float heatRate;
    float coolRate;
    float release;
    uint16_t noiseSeed;
    bool onFloor;
};

Blob blobs[kMaxBlobs];
uint8_t activeBlobs = 0;

// Settings
uint32_t waxColor = 0xFF2800;
uint32_t liquidColor = 0x1A0024;
uint8_t blobCount = 5;

float randomFloat(float from, float to)
{
    return from + (to - from) * (random(10001) / 10000.0f);
}

float clamp01(float value)
{
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

// Horizontal offset from b to a the short way around the rod.
float wrapDx(float a, float b, float width)
{
    float d = a - b;
    if (d > width / 2) {
        d -= width;
    } else if (d < -width / 2) {
        d += width;
    }
    return d;
}

uint32_t readColor(const JsonVariant &color, uint32_t fallback)
{
    if (color.is<uint32_t>()) {
        return color.as<uint32_t>();
    }
    if (color.is<JsonObject>()) {
        return color["r"].as<uint8_t>() << 16 |
               color["g"].as<uint8_t>() << 8 |
               color["b"].as<uint8_t>();
    }
    return fallback;
}

float baseRadius(uint8_t scale)
{
    return 1.6f + scale / 255.0f * 2.4f;
}

float ceilingFor(const Blob &blob, float radius)
{
    // Let the top of the blob press against (and flatten on) the top edge.
    return mySettings->matrixSettings.height - 1 - 0.4f * radius;
}

void randomizeCycle(Blob &blob)
{
    blob.heatRate = kHeatRate * randomFloat(0.7f, 1.3f);
    blob.coolRate = kCoolRate * randomFloat(0.7f, 1.3f);
    blob.release = kReleaseTemp * randomFloat(0.93f, 1.07f);
}

void setupBlobs(uint8_t scale)
{
    const float width = mySettings->matrixSettings.width;
    activeBlobs = blobCount;
    for (uint8_t i = 0; i < activeBlobs; ++i) {
        Blob &blob = blobs[i];
        blob.size = randomFloat(0.8f, 1.2f);
        blob.x = fmodf(i * width / activeBlobs + randomFloat(-1.0f, 1.0f) + width, width);
        blob.y = randomFloat(0.0f, ceilingFor(blob, baseRadius(scale) * blob.size));
        if (blob.y < 2.0f) {
            blob.y = 0.0f;
        }
        blob.vx = 0.0f;
        blob.vy = 0.0f;
        blob.temp = randomFloat(0.3f, 0.8f);
        blob.noiseSeed = random16();
        blob.onFloor = blob.y <= 0.0f;
        randomizeCycle(blob);
    }
}

void step(float dt, uint8_t scale)
{
    const float width = mySettings->matrixSettings.width;
    const float radius = baseRadius(scale);
    const uint32_t now = effectMillis();

    for (uint8_t i = 0; i < activeBlobs; ++i) {
        Blob &blob = blobs[i];
        const float r = radius * blob.size;
        const float ceiling = ceilingFor(blob, r);

        // Temperature: heated only while resting in the pool.
        const bool onFloor = blob.y <= 0.0f;
        if (onFloor && !blob.onFloor) {
            randomizeCycle(blob);
        }
        blob.onFloor = onFloor;
        if (onFloor) {
            blob.temp += blob.heatRate * dt * (1.0f - blob.temp);
        } else {
            const float cooling = blob.y > ceiling - kTopZone ? blob.coolRate * kTopCooling : blob.coolRate;
            blob.temp -= cooling * dt * blob.temp;
        }

        // Buoyancy and drag.
        blob.vy += kBuoyancy * (blob.temp - 0.5f) * dt;
        blob.vy -= blob.vy * kDrag * dt;
        blob.vy = constrain(blob.vy, -kMaxRise, kMaxRise);
        if (onFloor && blob.temp < blob.release) {
            blob.vy = min(blob.vy, 0.0f);
        }

        // Slow wander around the rod.
        const float wander = (static_cast<int>(inoise8(static_cast<uint16_t>(now / 40), blob.noiseSeed)) - 128) / 128.0f * kWander;
        blob.vx += (wander - blob.vx) * kWanderEase * dt;
    }

    // Blobs that overlap closely drift apart sideways.
    for (uint8_t i = 0; i < activeBlobs; ++i) {
        for (uint8_t j = i + 1; j < activeBlobs; ++j) {
            Blob &a = blobs[i];
            Blob &b = blobs[j];
            const float dx = wrapDx(b.x, a.x, width);
            const float dy = b.y - a.y;
            const float minDist = (a.size + b.size) * radius * 0.6f;
            const float dist2 = dx * dx + dy * dy;
            if (dist2 >= minDist * minDist) {
                continue;
            }
            const float push = kRepel * (minDist - sqrtf(dist2)) / minDist * dt;
            const float dir = dx >= 0.0f ? 1.0f : -1.0f;
            a.vx -= dir * push;
            b.vx += dir * push;
        }
    }

    for (uint8_t i = 0; i < activeBlobs; ++i) {
        Blob &blob = blobs[i];
        const float ceiling = ceilingFor(blob, radius * blob.size);

        blob.vx = constrain(blob.vx, -kMaxSideways, kMaxSideways);
        blob.x = fmodf(blob.x + blob.vx * dt, width);
        if (blob.x < 0.0f) {
            blob.x += width;
        }

        blob.y += blob.vy * dt;
        if (blob.y < 0.0f) {
            blob.y = 0.0f;
            blob.vy = max(blob.vy, 0.0f);
        } else if (blob.y > ceiling) {
            blob.y = ceiling;
            blob.vy = min(blob.vy, 0.0f);
        }
    }
}

void render(uint8_t scale)
{
    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;
    const float radius = baseRadius(scale);

    // Per-blob shape terms, computed once per frame.
    float stretch[kMaxBlobs];
    float invStretch[kMaxBlobs];
    float invReach2[kMaxBlobs];
    for (uint8_t i = 0; i < activeBlobs; ++i) {
        const float r = radius * blobs[i].size;
        stretch[i] = 1.0f + kStretch * min(fabsf(blobs[i].vy) / kMaxRise, 1.0f);
        invStretch[i] = 1.0f / stretch[i];
        invReach2[i] = 1.0f / (4.0f * r * r);
    }

    const CRGB wax(waxColor);
    const CRGB liquid(liquidColor);

    for (uint8_t y = 0; y < height; ++y) {
        const float light = 1.0f - kLightFalloff * y / max(1, height - 1);
        const float pool = kPool / ((y + 1.0f) * (y + 1.0f));

        for (uint8_t x = 0; x < width; ++x) {
            float field = pool;
            for (uint8_t i = 0; i < activeBlobs; ++i) {
                const float dx = wrapDx(x, blobs[i].x, width);
                const float dy = y - blobs[i].y;
                const float q = (dx * dx * stretch[i] + dy * dy * invStretch[i]) * invReach2[i];
                if (q < 1.0f) {
                    const float g = 1.0f - q;
                    field += g * g * kKernelNorm;
                }
            }

            // Soft threshold at field = 1 gives anti-aliased, gliding edges.
            const float t = clamp01((field - 0.75f) * 2.0f);
            const float coverage = t * t * (3.0f - 2.0f * t);
            // Thicker wax glows brighter.
            const float waxLight = light * (0.7f + 0.3f * clamp01(field - 1.0f));

            const float r = liquid.r * light + (wax.r * waxLight - liquid.r * light) * coverage;
            const float g = liquid.g * light + (wax.g * waxLight - liquid.g * light) * coverage;
            const float b = liquid.b * light + (wax.b * waxLight - liquid.b * light) * coverage;
            myMatrix->drawPixelXY(x, y, CRGB(static_cast<uint8_t>(r + 0.5f),
                                             static_cast<uint8_t>(g + 0.5f),
                                             static_cast<uint8_t>(b + 0.5f)));
        }
    }
}

} // namespace

LavaLampEffect::LavaLampEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    // Defaults for a lamp whose saved effect list predates this effect.
    settings.name = F("Lava Lamp");
    settings.scale = 80;
    settings.brightness = 120;
}

void LavaLampEffect::activate()
{
    setupBlobs(settings.scale);
}

void LavaLampEffect::tick()
{
    if (activeBlobs != blobCount) {
        setupBlobs(settings.scale);
    }

    // Physics runs in steps of at most kMaxStep; a stall is not fast-forwarded.
    float remaining = min(effectDelta(), 1.0f);
    while (remaining > 0.0f) {
        const float dt = min(remaining, kMaxStep);
        step(dt, settings.scale);
        remaining -= dt;
    }

    render(settings.scale);
}

void LavaLampEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("waxColor"))) {
        waxColor = readColor(json[F("waxColor")], waxColor);
    }
    if (json.containsKey(F("liquidColor"))) {
        liquidColor = readColor(json[F("liquidColor")], liquidColor);
    }
    if (json.containsKey(F("blobs"))) {
        blobCount = constrain(json[F("blobs")].as<uint8_t>(), 2, kMaxBlobs);
    }
}

void LavaLampEffect::writeSettings(JsonObject &json)
{
    json[F("waxColor")] = waxColor;
    json[F("liquidColor")] = liquidColor;
    json[F("blobs")] = blobCount;
}
