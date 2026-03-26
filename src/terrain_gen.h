#pragma once

#include <vk_types.h>
#include <FastNoise/FastNoise.h>
#include "random.h"
#include <vector>

struct SplinePoint {
    float noiseValue;
    float heightValue;
};

constexpr float lerp(float startValue, float endValue, float t) {
    return (1 - t) * startValue + t * endValue;
}

class TerrainGenerator {
public:
    static TerrainGenerator& instance()
    {
        static TerrainGenerator *instance = new TerrainGenerator();
        return *instance;
    }

    std::vector<float> GenerateHeightMap(int chunkX, int chunkZ) const;
    std::vector<float> GenerateCliffMap(int chunkX, int chunkZ) const;
    float SampleSurfaceHeight(int worldX, int worldZ) const;
    float SampleCliffMask(int worldX, int worldZ) const;
    float SampleDensity(int worldX, int worldY, int worldZ, float surfaceHeight, float cliffMask) const;
    float NormalizeHeight(std::vector<float>& map, int yScale, int xScale, int x, int y) const;
private:
    TerrainGenerator() {
        _seed = Random::generate(0, 1337);

        _erosion = FastNoise::NewFromEncodedNodeTree("FwAAAAAAexQuv83MTL5mZgbAIgApXJNBZmZmvxAAbxKDOg0ACAAAAArXI0AHAAB7FC4/AAAAgD8Aw/XwQQ==");
        _peaks = FastNoise::NewFromEncodedNodeTree("EwCamRk/IgDXo3A/zcwMQBcAuB6FPpqZqcA9Cte+w/XoQCIAexS+QK5HwUAQAIXr0UAPAAkAAABcjyJACQAAXI/CPgB7FK4/AI/C9T0=");
        _continental = FastNoise::NewFromEncodedNodeTree("FwAK16M8w/Wov7geBb8UrkdAIgCkcA1BCtejPA0ABAAAALgeZUAIAAAAAAA/AFyPwj8=");

        auto overhangSource = FastNoise::New<FastNoise::OpenSimplex2S>();
        auto overhangFractal = FastNoise::New<FastNoise::FractalRidged>();
        overhangFractal->SetSource(overhangSource);
        overhangFractal->SetGain(0.55f);
        overhangFractal->SetWeightedStrength(0.2f);
        overhangFractal->SetOctaveCount(4);
        overhangFractal->SetLacunarity(2.1f);
        _overhangNoise = overhangFractal;

        auto caveSource = FastNoise::New<FastNoise::OpenSimplex2>();
        auto caveFractal = FastNoise::New<FastNoise::FractalFBm>();
        caveFractal->SetSource(caveSource);
        caveFractal->SetGain(0.5f);
        caveFractal->SetWeightedStrength(0.15f);
        caveFractal->SetOctaveCount(3);
        caveFractal->SetLacunarity(2.0f);
        _caveNoise = caveFractal;
    }   


    // Noise generators
    FastNoise::SmartNode<> _erosion;
    FastNoise::SmartNode<> _peaks;
    FastNoise::SmartNode<> _continental;
    FastNoise::SmartNode<> _overhangNoise;
    FastNoise::SmartNode<> _caveNoise;

    std::vector<SplinePoint> _erosionSplines = {
        { -1.0f, 50.0f },
        { 0.3f, 100.0f },
        { 0.4f, 150.0f },
        { 1.0f, 150.0f }
    };

    std::vector<SplinePoint> _peakSplines = {
        { -1.0f, 0.0f },
        { -0.6f, 20.0f },
        { -0.2f, 30.0f },
        { 0.0f, 30.0f },
        { 0.2f, 120.0f },
        { 1.0f, 150.0f }
    };

    std::vector<SplinePoint> _continentalSplines = {
        {-1.0f, 0.0f },
        { -0.5f, 0.0f },
        { -0.25f, 20.0f },
        { 0.0f, 30.0f },
        { 0.1f, 60.0f },
        { 0.5f, 70.0f },
        { 1.0f, 90.0f }
    };

    int _seed;

    float map_height(float noise, const std::vector<SplinePoint>& splinePoints) const;
    float SampleMountainMask(int worldX, int worldZ) const;
    float Sample2DNoise(const FastNoise::SmartNode<>& noise, int worldX, int worldZ) const;
    float Sample3DNoise(const FastNoise::SmartNode<>& noise, float worldX, float worldY, float worldZ, float frequencyX, float frequencyY, float frequencyZ, int seedOffset = 0) const;

};
