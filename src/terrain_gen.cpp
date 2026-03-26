#include "terrain_gen.h"
#include "constants.h"
#include <algorithm>
#include <cmath>

constexpr float TerrainFrequency = 0.001f;
constexpr float CaveFrequencyXZ = 0.045f;
constexpr float CaveFrequencyY = 0.03f;
constexpr float OverhangFrequencyXZ = 0.025f;
constexpr float OverhangFrequencyY = 0.010f;

namespace {
    constexpr float saturate(float value)
    {
        return std::clamp(value, 0.0f, 1.0f);
    }

    constexpr float smoothstep(float edge0, float edge1, float value)
    {
        if (edge0 == edge1) {
            return value < edge0 ? 0.0f : 1.0f;
        }

        float t = saturate((value - edge0) / (edge1 - edge0));
        return t * t * (3.0f - (2.0f * t));
    }
}

float TerrainGenerator::NormalizeHeight(std::vector<float> &map, int yScale, int xScale, int x, int y) const
{
    float height = map[(y * xScale) + x];
    float normalized = (height + 1.0f) / 2.0f;
    float scaled_value = normalized * yScale;
    return scaled_value;
}

float TerrainGenerator::map_height(float noise, const std::vector<SplinePoint> &splinePoints) const
{
    // Find the interval that contains the noise value
    for (size_t i = 0; i < splinePoints.size() - 1; ++i) {
        if (noise >= splinePoints[i].noiseValue && noise <= splinePoints[i + 1].noiseValue) {
            // Calculate the t value for interpolation
            float t = (noise - splinePoints[i].noiseValue) / 
                      (splinePoints[i + 1].noiseValue - splinePoints[i].noiseValue);
            
            // Interpolate linearly between the two spline points
            return lerp(splinePoints[i].heightValue, splinePoints[i + 1].heightValue, t);
        }
    }
    
    // If noise is out of the bounds of the spline points, clamp it to the nearest boundary
    if (noise < splinePoints.front().noiseValue) {
        return splinePoints.front().heightValue;
    }
    if (noise > splinePoints.back().noiseValue) {
        return splinePoints.back().heightValue;
    }

    return 0.0f; 
}

float TerrainGenerator::Sample2DNoise(const FastNoise::SmartNode<>& noise, int worldX, int worldZ) const
{
    return noise->GenSingle2D(static_cast<float>(worldX) * TerrainFrequency, static_cast<float>(worldZ) * TerrainFrequency, _seed);
}

float TerrainGenerator::Sample3DNoise(const FastNoise::SmartNode<>& noise, float worldX, float worldY, float worldZ, float frequencyX, float frequencyY, float frequencyZ, int seedOffset) const
{
    return noise->GenSingle3D(
        worldX * frequencyX,
        worldY * frequencyY,
        worldZ * frequencyZ,
        _seed + seedOffset
    );
}

float TerrainGenerator::SampleMountainMask(int worldX, int worldZ) const
{
    float peaksHeight = map_height(Sample2DNoise(_peaks, worldX, worldZ), _peakSplines);
    float continentalHeight = map_height(Sample2DNoise(_continental, worldX, worldZ), _continentalSplines);

    float peaksMask = smoothstep(75.0f, 135.0f, peaksHeight);
    float landMask = smoothstep(static_cast<float>(SEA_LEVEL) - 8.0f, static_cast<float>(SEA_LEVEL) + 28.0f, continentalHeight);
    return peaksMask * landMask;
}

float TerrainGenerator::SampleSurfaceHeight(int worldX, int worldZ) const
{
    float erosionHeight = map_height(Sample2DNoise(_erosion, worldX, worldZ), _erosionSplines);
    float peaksHeight = map_height(Sample2DNoise(_peaks, worldX, worldZ), _peakSplines);
    float continentalHeight = map_height(Sample2DNoise(_continental, worldX, worldZ), _continentalSplines);

    float height = (erosionHeight + peaksHeight + continentalHeight) / 3.0f;
    float mountainBoost = SampleMountainMask(worldX, worldZ) * 24.0f;

    return std::clamp(height + mountainBoost, 0.0f, static_cast<float>(CHUNK_HEIGHT - 1));
}

float TerrainGenerator::SampleCliffMask(int worldX, int worldZ) const
{
    float slopeX = std::abs(SampleSurfaceHeight(worldX + 1, worldZ) - SampleSurfaceHeight(worldX - 1, worldZ));
    float slopeZ = std::abs(SampleSurfaceHeight(worldX, worldZ + 1) - SampleSurfaceHeight(worldX, worldZ - 1));
    float slope = std::max(slopeX, slopeZ);

    float slopeMask = smoothstep(6.0f, 20.0f, slope);
    float mountainMask = SampleMountainMask(worldX, worldZ);
    return saturate((slopeMask * 0.75f) + (mountainMask * 0.35f));
}

float TerrainGenerator::SampleDensity(int worldX, int worldY, int worldZ, float surfaceHeight, float cliffMask) const
{
    float density = surfaceHeight - static_cast<float>(worldY);
    float depthBelowSurface = surfaceHeight - static_cast<float>(worldY);

    float cliffBandCenter = surfaceHeight - 6.0f;
    float cliffBand = 1.0f - smoothstep(6.0f, 24.0f, std::abs(static_cast<float>(worldY) - cliffBandCenter));
    float overhangNoise = Sample3DNoise(_overhangNoise, static_cast<float>(worldX), static_cast<float>(worldY), static_cast<float>(worldZ), OverhangFrequencyXZ, OverhangFrequencyY, OverhangFrequencyXZ, 17);
    float overhangStrength = std::max(0.0f, overhangNoise - 0.15f) * 22.0f;
    density += cliffMask * cliffBand * overhangStrength;

    float caveDepthMask = smoothstep(10.0f, 28.0f, depthBelowSurface) * (1.0f - smoothstep(80.0f, 140.0f, depthBelowSurface));
    float caveHeightMask = smoothstep(12.0f, static_cast<float>(SEA_LEVEL) + 24.0f, static_cast<float>(worldY));
    float caveNoise = Sample3DNoise(_caveNoise, static_cast<float>(worldX), static_cast<float>(worldY), static_cast<float>(worldZ), CaveFrequencyXZ, CaveFrequencyY, CaveFrequencyXZ, 53);
    float caveCarve = std::max(0.0f, std::abs(caveNoise) - 0.60f) * 36.0f;
    density -= caveDepthMask * caveHeightMask * caveCarve;

    return density;
}

std::vector<float> TerrainGenerator::GenerateHeightMap(int chunkX, int chunkZ) const
{
    std::vector<float> heightMap(CHUNK_SIZE * CHUNK_SIZE);

    for (int z = 0; z < CHUNK_SIZE; z++) {
        for (int x = 0; x < CHUNK_SIZE; x++) {
            int worldX = chunkX + x;
            int worldZ = chunkZ + z;
            heightMap[(z * CHUNK_SIZE) + x] = SampleSurfaceHeight(worldX, worldZ);
        }
    }

    return heightMap;
}

std::vector<float> TerrainGenerator::GenerateCliffMap(int chunkX, int chunkZ) const
{
    std::vector<float> cliffMap(CHUNK_SIZE * CHUNK_SIZE);

    for (int z = 0; z < CHUNK_SIZE; z++) {
        for (int x = 0; x < CHUNK_SIZE; x++) {
            int worldX = chunkX + x;
            int worldZ = chunkZ + z;
            cliffMap[(z * CHUNK_SIZE) + x] = SampleCliffMask(worldX, worldZ);
        }
    }

    return cliffMap;
}
