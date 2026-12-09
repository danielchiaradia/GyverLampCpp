#include "EmbersEffect.h"

using namespace ambient;

namespace {

// Coal glow: noise feature size (cells around the rod's circle radius) and
// how fast the glow pattern changes (cells per second).
const float kCoarseRadius = 0.9f;
const float kCoarseDrift = 0.14f;
const float kFineRadius = 2.0f;
const float kFineDrift = 0.35f;
const float kFineWeight = 0.35f;
// The wavy top of the bed.
const float kEdgeRadius = 0.6f;
const float kEdgeDrift = 0.05f;
const float kEdgeWave = 0.35f;
// Bed height at scale 0 and 255, as a fraction of the matrix height.
const float kMinBed = 0.15f;
const float kMaxBed = 0.6f;
// Contrast: heat below kHeatFloor is dark coal; kHeatGamma > 1 keeps most red.
const float kHeatFloor = 0.2f;
const float kHeatRange = 0.65f;
const float kHeatGamma = 1.5f;

// Heat colours from cold coal to white-hot.
const FColor kEmber[] = {
    FColor(6.0f, 0.0f, 0.0f),
    FColor(80.0f, 4.0f, 0.0f),
    FColor(190.0f, 28.0f, 0.0f),
    FColor(255.0f, 85.0f, 4.0f),
    FColor(255.0f, 165.0f, 45.0f),
};

// Warm haze above the bed, fading over kHazeFalloff px.
const FColor kHaze(26.0f, 4.0f, 0.0f);
const float kHazeFalloff = 3.0f;

// Sparks.
const float kMaxSparksPerSecond = 2.0f;
const float kSparkMinRise = 1.5f;
const float kSparkMaxRise = 3.0f;
const float kSparkDrag = 0.35f;
const float kSparkWobble = 0.8f;
const float kSparkMinLife = 2.0f;
const float kSparkMaxLife = 4.0f;
const float kSparkRadius = 0.9f;
const FColor kSparkHot(255.0f, 150.0f, 40.0f);
const FColor kSparkCool(180.0f, 25.0f, 0.0f);

} // namespace

EmbersEffect::EmbersEffect(const String &id)
    : Effect(id)
{
    timing = Timing::Continuous;
    settings.name = F("Embers");
    settings.scale = 90;
    settings.brightness = 120;
}

void EmbersEffect::activate()
{
    for (Spark &spark : sparks) {
        spark.alive = false;
    }
    spawnAccumulator = 0.0f;
}

void EmbersEffect::spawnSpark(float bedTop)
{
    for (Spark &spark : sparks) {
        if (spark.alive) {
            continue;
        }
        spark.x = randomFloat(0.0f, mySettings->matrixSettings.width);
        spark.y = bedTop;
        spark.vx = randomFloat(-0.3f, 0.3f);
        spark.vy = randomFloat(kSparkMinRise, kSparkMaxRise);
        spark.age = 0.0f;
        spark.life = randomFloat(kSparkMinLife, kSparkMaxLife);
        spark.seed = random16();
        spark.alive = true;
        return;
    }
}

void EmbersEffect::tick()
{
    const float dt = min(effectDelta(), 0.2f);
    const uint8_t width = mySettings->matrixSettings.width;
    const uint8_t height = mySettings->matrixSettings.height;
    const float bedHeight = height * lerp(kMinBed, kMaxBed, settings.scale / 255.0f);

    coarseDrift += toFixed(kCoarseDrift * dt);
    fineDrift += toFixed(kFineDrift * dt);
    edgeDrift += toFixed(kEdgeDrift * dt);
    wobbleTime = wrapAdd(wobbleTime, 40.0f * dt, 65536.0f);

    coarse.prepare(kCoarseRadius);
    fine.prepare(kFineRadius);
    edge.prepare(kEdgeRadius);

    for (uint8_t x = 0; x < width; ++x) {
        const float wave = edge.sample(x, edgeDrift, 0x3000000, 0x1000000);
        const float bedTop = bedHeight * (1.0f - kEdgeWave / 2 + kEdgeWave * wave);

        for (uint8_t y = 0; y < height; ++y) {
            // Coals: fully inside below bedTop - 2, gone above bedTop + 0.5.
            const float inBed = smoothstep(bedTop + 0.5f, bedTop - 2.0f, y);
            FColor pixel = kHaze * (expf(-max(0.0f, y - bedTop) / kHazeFalloff) * (1.0f - inBed));
            if (inBed > 0.0f) {
                // Drift the two octaves in different directions.
                const float heat = coarse.sample(x, coarseDrift, 0x1000000, 0x800000 + toFixed(y * coarse.pitch())) * (1.0f - kFineWeight) +
                                   fine.sample(x, 0x2000000, fineDrift, 0x900000 + toFixed(y * fine.pitch())) * kFineWeight;
                const float glow = powf(clamp01((heat - kHeatFloor) / kHeatRange), kHeatGamma);
                pixel += gradient(kEmber, 5, glow) * inBed;
            }
            setPixel(x, y, pixel);
        }
    }

    spawnAccumulator += sparkRate / 255.0f * kMaxSparksPerSecond * dt;
    while (spawnAccumulator >= 1.0f) {
        spawnAccumulator -= 1.0f;
        spawnSpark(bedHeight * 0.8f);
    }

    for (Spark &spark : sparks) {
        if (!spark.alive) {
            continue;
        }
        spark.age += dt;
        const float wobble = (inoise8(static_cast<uint16_t>(wobbleTime), spark.seed) - 128) / 128.0f * kSparkWobble;
        spark.vx += (wobble - spark.vx) * dt;
        spark.vy -= spark.vy * kSparkDrag * dt;
        spark.x = wrapAdd(spark.x, spark.vx * dt, width);
        spark.y += spark.vy * dt;
        if (spark.age >= spark.life || spark.y > height + kSparkRadius) {
            spark.alive = false;
            continue;
        }
        const float t = spark.age / spark.life;
        addGlow(spark.x, spark.y, kSparkRadius, lerp(kSparkHot, kSparkCool, t) * ((1.0f - t) * (1.0f - t)));
    }
}

void EmbersEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("sparks"))) {
        sparkRate = json[F("sparks")].as<uint8_t>();
    }
}

void EmbersEffect::writeSettings(JsonObject &json)
{
    json[F("sparks")] = sparkRate;
}
