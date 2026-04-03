#include "chunk_lighting.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include <tracy/Tracy.hpp>

#include "terrain_gen.h"

namespace
{
    constexpr uint8_t MinimumWaterLight = 2;
    constexpr uint8_t WaterVerticalAbsorption = 1;
    constexpr uint8_t WaterLateralAbsorption = 2;
    constexpr uint8_t HorizontalAbsorption = 1;

    struct LightCell
    {
        bool solid{true};
        bool water{false};
        bool directSky{false};
        uint8_t sunlight{0};
        glm::u8vec3 localLight{0, 0, 0};
    };

    struct AxisSample
    {
        int delta{0};
        int wrapped{0};
    };

    struct LightCoord
    {
        uint16_t x{0};
        uint16_t y{0};
        uint16_t z{0};
    };

    [[nodiscard]] constexpr size_t light_index(const int domainSize, const int x, const int y, const int z) noexcept
    {
        return static_cast<size_t>(x) +
            (static_cast<size_t>(z) * static_cast<size_t>(domainSize)) +
            (static_cast<size_t>(y) * static_cast<size_t>(domainSize) * static_cast<size_t>(domainSize));
    }

    [[nodiscard]] constexpr bool in_bounds(const int domainSize, const int domainHeight, const int x, const int y, const int z) noexcept
    {
        return x >= 0 && x < domainSize &&
            y >= 0 && y < domainHeight &&
            z >= 0 && z < domainSize;
    }

    [[nodiscard]] constexpr int wrap_axis(const int value, const int extent) noexcept
    {
        const int mod = value % extent;
        return mod < 0 ? mod + extent : mod;
    }

    [[nodiscard]] constexpr uint8_t sunlight_attenuation(const bool water, const int y, const int seaLevel, const bool downward) noexcept
    {
        if (water && y <= seaLevel)
        {
            return downward ? WaterVerticalAbsorption : WaterLateralAbsorption;
        }

        return HorizontalAbsorption;
    }

    [[nodiscard]] const ChunkData* source_chunk_for_delta(const ChunkNeighborhood& neighborhood, const int deltaX, const int deltaZ) noexcept
    {
        if (deltaX == 0 && deltaZ == 0)
        {
            return neighborhood.center.get();
        }

        return neighborhood.get_by_offset(deltaX, deltaZ);
    }

    [[nodiscard]] bool has_any_local_light(const glm::u8vec3& light) noexcept
    {
        return light.r > 0 || light.g > 0 || light.b > 0;
    }
}

std::shared_ptr<ChunkData> ChunkLighting::solve_skylight(const ChunkNeighborhood& neighborhood)
{
    ZoneScopedN("ChunkLighting::Solve");
    if (neighborhood.center == nullptr)
    {
        return {};
    }

    const int seaLevel = TerrainGenerator::sea_level();
    const int chunkVoxelWidth = neighborhood.center->voxelWidth;
    const int chunkVoxelHeight = neighborhood.center->voxelHeight;
    const int lightHalo = std::min<int>(chunkVoxelWidth, MAX_LIGHT_LEVEL);
    const int lightDomainSize = chunkVoxelWidth + (lightHalo * 2);
    const int lightDomainHeight = chunkVoxelHeight;
    const int centerOffset = lightHalo;

    std::vector<AxisSample> xSamples(static_cast<size_t>(lightDomainSize));
    std::vector<AxisSample> zSamples(static_cast<size_t>(lightDomainSize));
    for (int i = 0; i < lightDomainSize; ++i)
    {
        const int local = i - centerOffset;
        xSamples[static_cast<size_t>(i)] = AxisSample{
            .delta = local < 0 ? -1 : (local >= chunkVoxelWidth ? 1 : 0),
            .wrapped = wrap_axis(local, chunkVoxelWidth)
        };
        zSamples[static_cast<size_t>(i)] = AxisSample{
            .delta = local < 0 ? -1 : (local >= chunkVoxelWidth ? 1 : 0),
            .wrapped = wrap_axis(local, chunkVoxelWidth)
        };
    }

    std::array<const ChunkData*, 9> chunkGrid{
        source_chunk_for_delta(neighborhood, -1, -1),
        source_chunk_for_delta(neighborhood, 0, -1),
        source_chunk_for_delta(neighborhood, 1, -1),
        source_chunk_for_delta(neighborhood, -1, 0),
        source_chunk_for_delta(neighborhood, 0, 0),
        source_chunk_for_delta(neighborhood, 1, 0),
        source_chunk_for_delta(neighborhood, -1, 1),
        source_chunk_for_delta(neighborhood, 0, 1),
        source_chunk_for_delta(neighborhood, 1, 1)
    };
    const auto grid_index = [](const int deltaX, const int deltaZ) noexcept
    {
        return static_cast<size_t>(deltaX + 1) + (static_cast<size_t>(deltaZ + 1) * 3u);
    };

    std::vector<LightCell> domain(
        static_cast<size_t>(lightDomainSize) *
        static_cast<size_t>(lightDomainSize) *
        static_cast<size_t>(lightDomainHeight));

    {
        ZoneScopedN("ChunkLighting::BuildDomain");
        for (int x = 0; x < lightDomainSize; ++x)
        {
            const AxisSample xSample = xSamples[static_cast<size_t>(x)];
            for (int z = 0; z < lightDomainSize; ++z)
            {
                const AxisSample zSample = zSamples[static_cast<size_t>(z)];
                const ChunkData* const sourceChunk = chunkGrid[grid_index(xSample.delta, zSample.delta)];
                for (int y = 0; y < lightDomainHeight; ++y)
                {
                    LightCell& cell = domain[light_index(lightDomainSize, x, y, z)];
                    if (sourceChunk == nullptr)
                    {
                        cell = LightCell{};
                        continue;
                    }

                    const Block& block = sourceChunk->blocks[xSample.wrapped][y][zSample.wrapped];
                    cell.solid = block._solid;
                    cell.water = block._type == BlockType::WATER;
                    cell.directSky = false;
                    cell.sunlight = 0;
                    cell.localLight = glm::u8vec3{0, 0, 0};

                    const BlockEmissionDef emission = get_block_emission(block._type);
                    if (!emission.emits || emission.intensity == 0)
                    {
                        continue;
                    }

                    const auto intensity = static_cast<uint16_t>(emission.intensity);
                    cell.localLight = glm::u8vec3{
                        static_cast<uint8_t>((static_cast<uint16_t>(emission.color.r) * intensity) / 255),
                        static_cast<uint8_t>((static_cast<uint16_t>(emission.color.g) * intensity) / 255),
                        static_cast<uint8_t>((static_cast<uint16_t>(emission.color.b) * intensity) / 255)
                    };
                }
            }
        }
    }

    std::vector<LightCoord> skylightFrontier{};
    skylightFrontier.reserve(static_cast<size_t>(lightDomainSize) * static_cast<size_t>(lightDomainSize));
    {
        ZoneScopedN("ChunkLighting::SeedSkylight");
        for (int x = 0; x < lightDomainSize; ++x)
        {
            for (int z = 0; z < lightDomainSize; ++z)
            {
                uint8_t sunlight = MAX_LIGHT_LEVEL;
                for (int y = lightDomainHeight - 1; y >= 0; --y)
                {
                    LightCell& cell = domain[light_index(lightDomainSize, x, y, z)];
                    if (cell.solid)
                    {
                        sunlight = 0;
                        cell.directSky = false;
                        cell.sunlight = 0;
                        continue;
                    }

                    cell.sunlight = sunlight;
                    cell.directSky = sunlight == MAX_LIGHT_LEVEL;
                    if (cell.water && y <= seaLevel && sunlight > MinimumWaterLight)
                    {
                        sunlight = static_cast<uint8_t>(std::max<int>(MinimumWaterLight, sunlight - WaterVerticalAbsorption));
                    }
                }
            }
        }
    }

    constexpr std::array<glm::ivec3, 9> PropagationOffsets{{
        { 1, 0, 0 },
        { -1, 0, 0 },
        { 0, 0, 1 },
        { 0, 0, -1 },
        { 1, 0, 1 },
        { 1, 0, -1 },
        { -1, 0, 1 },
        { -1, 0, -1 },
        { 0, -1, 0 }
    }};

    {
        ZoneScopedN("ChunkLighting::SeedSkylightPropagation");
        for (int x = 0; x < lightDomainSize; ++x)
        {
            for (int z = 0; z < lightDomainSize; ++z)
            {
                for (int y = 0; y < lightDomainHeight; ++y)
                {
                    const LightCell& cell = domain[light_index(lightDomainSize, x, y, z)];
                    if (cell.solid || cell.sunlight <= 1)
                    {
                        continue;
                    }

                    bool seedsPropagation = false;
                    for (const glm::ivec3 offset : PropagationOffsets)
                    {
                        const int nextX = x + offset.x;
                        const int nextY = y + offset.y;
                        const int nextZ = z + offset.z;
                        if (!in_bounds(lightDomainSize, lightDomainHeight, nextX, nextY, nextZ))
                        {
                            continue;
                        }

                        const LightCell& nextCell = domain[light_index(lightDomainSize, nextX, nextY, nextZ)];
                        if (nextCell.solid)
                        {
                            continue;
                        }

                        const uint8_t attenuation = sunlight_attenuation(nextCell.water, nextY, seaLevel, offset.y < 0);
                        if (cell.sunlight <= attenuation)
                        {
                            continue;
                        }

                        const uint8_t propagated = static_cast<uint8_t>(cell.sunlight - attenuation);
                        if (nextCell.sunlight < propagated)
                        {
                            seedsPropagation = true;
                            break;
                        }
                    }

                    if (seedsPropagation)
                    {
                        skylightFrontier.push_back(LightCoord{
                            .x = static_cast<uint16_t>(x),
                            .y = static_cast<uint16_t>(y),
                            .z = static_cast<uint16_t>(z)
                        });
                    }
                }
            }
        }
    }
    TracyPlot("ChunkLighting Skylight Frontier Seeds", static_cast<int64_t>(skylightFrontier.size()));

    {
        ZoneScopedN("ChunkLighting::PropagateSkylight");
        size_t frontierHead = 0;
        while (frontierHead < skylightFrontier.size())
        {
            const LightCoord current = skylightFrontier[frontierHead++];
            const uint8_t currentLight = domain[light_index(lightDomainSize, current.x, current.y, current.z)].sunlight;
            if (currentLight <= 1)
            {
                continue;
            }

            for (const glm::ivec3 offset : PropagationOffsets)
            {
                const int nextX = static_cast<int>(current.x) + offset.x;
                const int nextY = static_cast<int>(current.y) + offset.y;
                const int nextZ = static_cast<int>(current.z) + offset.z;
                if (!in_bounds(lightDomainSize, lightDomainHeight, nextX, nextY, nextZ))
                {
                    continue;
                }

                LightCell& nextCell = domain[light_index(lightDomainSize, nextX, nextY, nextZ)];
                if (nextCell.solid)
                {
                    continue;
                }

                const uint8_t attenuation = sunlight_attenuation(nextCell.water, nextY, seaLevel, offset.y < 0);
                if (currentLight <= attenuation)
                {
                    continue;
                }

                const uint8_t propagatedBase = static_cast<uint8_t>(currentLight - attenuation);
                const uint8_t propagated = (nextCell.directSky && nextCell.sunlight == MAX_LIGHT_LEVEL) ?
                    nextCell.sunlight :
                    (nextCell.water && propagatedBase > 0 ?
                    static_cast<uint8_t>(std::max<int>(MinimumWaterLight, propagatedBase)) :
                    propagatedBase);
                if (nextCell.sunlight >= propagated)
                {
                    continue;
                }

                nextCell.sunlight = propagated;
                skylightFrontier.push_back(LightCoord{
                    .x = static_cast<uint16_t>(nextX),
                    .y = static_cast<uint16_t>(nextY),
                    .z = static_cast<uint16_t>(nextZ)
                });
            }
        }
    }

    std::vector<LightCoord> localLightFrontier{};
    localLightFrontier.reserve(128);
    {
        ZoneScopedN("ChunkLighting::SeedLocalLight");
        for (int x = 0; x < lightDomainSize; ++x)
        {
            for (int z = 0; z < lightDomainSize; ++z)
            {
                for (int y = 0; y < lightDomainHeight; ++y)
                {
                    const LightCell& cell = domain[light_index(lightDomainSize, x, y, z)];
                    if (!has_any_local_light(cell.localLight))
                    {
                        continue;
                    }

                    localLightFrontier.push_back(LightCoord{
                        .x = static_cast<uint16_t>(x),
                        .y = static_cast<uint16_t>(y),
                        .z = static_cast<uint16_t>(z)
                    });
                }
            }
        }
    }
    TracyPlot("ChunkLighting Local Frontier Seeds", static_cast<int64_t>(localLightFrontier.size()));

    constexpr std::array<glm::ivec3, 6> LocalLightOffsets{{
        { 1, 0, 0 },
        { -1, 0, 0 },
        { 0, 1, 0 },
        { 0, -1, 0 },
        { 0, 0, 1 },
        { 0, 0, -1 }
    }};

    {
        ZoneScopedN("ChunkLighting::PropagateLocalLight");
        size_t frontierHead = 0;
        while (frontierHead < localLightFrontier.size())
        {
            const LightCoord current = localLightFrontier[frontierHead++];
            const glm::u8vec3 currentLight = domain[light_index(lightDomainSize, current.x, current.y, current.z)].localLight;
            if (currentLight.r <= 1 && currentLight.g <= 1 && currentLight.b <= 1)
            {
                continue;
            }

            for (const glm::ivec3 offset : LocalLightOffsets)
            {
                const int nextX = static_cast<int>(current.x) + offset.x;
                const int nextY = static_cast<int>(current.y) + offset.y;
                const int nextZ = static_cast<int>(current.z) + offset.z;
                if (!in_bounds(lightDomainSize, lightDomainHeight, nextX, nextY, nextZ))
                {
                    continue;
                }

                LightCell& nextCell = domain[light_index(lightDomainSize, nextX, nextY, nextZ)];
                if (nextCell.solid)
                {
                    continue;
                }

                const uint8_t attenuation = (nextCell.water && nextY <= seaLevel) ? WaterLateralAbsorption : HorizontalAbsorption;
                const glm::u8vec3 propagated{
                    static_cast<uint8_t>(currentLight.r > attenuation ? currentLight.r - attenuation : 0),
                    static_cast<uint8_t>(currentLight.g > attenuation ? currentLight.g - attenuation : 0),
                    static_cast<uint8_t>(currentLight.b > attenuation ? currentLight.b - attenuation : 0)
                };

                if (propagated.r <= nextCell.localLight.r &&
                    propagated.g <= nextCell.localLight.g &&
                    propagated.b <= nextCell.localLight.b)
                {
                    continue;
                }

                nextCell.localLight = glm::u8vec3{
                    std::max(nextCell.localLight.r, propagated.r),
                    std::max(nextCell.localLight.g, propagated.g),
                    std::max(nextCell.localLight.b, propagated.b)
                };
                localLightFrontier.push_back(LightCoord{
                    .x = static_cast<uint16_t>(nextX),
                    .y = static_cast<uint16_t>(nextY),
                    .z = static_cast<uint16_t>(nextZ)
                });
            }
        }
    }

    {
        ZoneScopedN("ChunkLighting::WriteBackCenterChunk");
        auto litChunk = std::make_shared<ChunkData>(*neighborhood.center);
        for (int x = 0; x < chunkVoxelWidth; ++x)
        {
            for (int z = 0; z < chunkVoxelWidth; ++z)
            {
                for (int y = 0; y < lightDomainHeight; ++y)
                {
                    const LightCell& solved = domain[light_index(lightDomainSize, x + centerOffset, y, z + centerOffset)];
                    litChunk->blocks[x][y][z]._sunlight = solved.sunlight;
                    litChunk->blocks[x][y][z]._localLight = LocalLight{
                        .r = solved.localLight.r,
                        .g = solved.localLight.g,
                        .b = solved.localLight.b
                    };
                }
            }
        }

        return litChunk;
    }
}
