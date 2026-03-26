#include "chunk.h"
#include <terrain_gen.h>
#include "tracy/Tracy.hpp"

void Chunk::reset(ChunkCoord newCoord)
{
    _position = glm::ivec2(newCoord.x * CHUNK_SIZE, newCoord.z * CHUNK_SIZE);
    _hasWater = false;
    //_isValid = false;
    // _mesh = std::make_shared<Mesh>();
}

void Chunk::generate(const TerrainGenerator& generator)
{
        ZoneScopedN("Generate chunk");

        std::vector<float> chunkHeightMap = generator.GenerateHeightMap(_position.x, _position.y);
        std::vector<float> cliffMap = generator.GenerateCliffMap(_position.x, _position.y);
        for(int x = 0; x < CHUNK_SIZE; x++)
            {
            for(int z = 0; z < CHUNK_SIZE; z++)
            {
                int worldX = x + _position.x;
                int worldZ = z + _position.y;
                float surfaceHeight = chunkHeightMap[(z * CHUNK_SIZE) + x];
                float cliffMask = cliffMap[(z * CHUNK_SIZE) + x];

                for (int y = 0; y < CHUNK_HEIGHT; y++)
                {
                    Block& block = _blocks[x][y][z];
                    float density = generator.SampleDensity(worldX, y, worldZ, surfaceHeight, cliffMask);
                    block._solid = density > 0.0f;
                    block._type = block._solid ? BlockType::STONE : BlockType::AIR;
                    block._sunlight = 0;
                }

                bool openToSky = true;
                int surfaceDepth = 0;
                for (int y = CHUNK_HEIGHT - 1; y >= 0; y--)
                {
                    Block& block = _blocks[x][y][z];

                    if (block._solid) {
                        bool useSurfaceSoil = (openToSky || surfaceDepth > 0) && surfaceDepth < 4 && cliffMask < 0.55f;
                        block._type = useSurfaceSoil ? BlockType::GROUND : BlockType::STONE;
                        block._sunlight = 0;
                        openToSky = false;
                        surfaceDepth++;
                    } else if (openToSky && y <= SEA_LEVEL) {
                        block._type = BlockType::WATER;
                        int sunlight = std::max(static_cast<int>(MAX_LIGHT_LEVEL) - (static_cast<int>(SEA_LEVEL) - y), 0);
                        block._sunlight = static_cast<uint8_t>(std::clamp(sunlight, 1, static_cast<int>(MAX_LIGHT_LEVEL)));
                        surfaceDepth = 0;
                        _hasWater = true;
                    } else {
                        block._type = BlockType::AIR;
                        block._sunlight = openToSky ? MAX_LIGHT_LEVEL : 0;
                        surfaceDepth = 0;
                    }
                }
            }
        }
}


//This returns the block at the world coordinates of pos.
//This is why we normalize the position value passed in.
Block* Chunk::get_block(const glm::ivec3& localPos)
{
    if (Chunk::is_outside_chunk(localPos))
    {
        return nullptr;
    }

    return &_blocks[localPos.x][localPos.y][localPos.z];
}

glm::ivec3 Chunk::get_world_pos(const glm::ivec3& localPos)
{
    return { localPos.x + _position.x, localPos.y, localPos.z + _position.y };
}

