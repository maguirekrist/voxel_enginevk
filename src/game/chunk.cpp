#include "chunk.h"
#include <world/terrain_gen.h>
#include <tracy/Tracy.hpp>
#include <render/mesh_release_queue.h>

void Chunk::reset(const ChunkCoord chunkCoord, const int chunkVoxelWidth, const int chunkVoxelHeight)
{
    _data = std::make_shared<ChunkData>(
        chunkCoord,
        glm::ivec2(chunkCoord.x * chunkVoxelWidth, chunkCoord.z * chunkVoxelWidth),
        chunkVoxelWidth,
        chunkVoxelHeight);
    _state = ChunkState::Uninitialized;
    _gen.fetch_add(1, std::memory_order_acq_rel);

    auto old_mesh_data = std::make_shared<ChunkMeshData>();
    _meshData.swap(old_mesh_data);
}

void ChunkData::generate()
{
    ZoneScopedN("Generate Chunk Data");
    const TerrainGenerator& terrainGenerator = TerrainGenerator::instance();
    WorldGenerationChunkResult generation{};
    {
        ZoneScopedN("ChunkData::GenerateChunkPipeline");
        generation = terrainGenerator.GenerateChunkPipeline(position.x, position.y);
    }
    {
        ZoneScopedN("ChunkData::RasterizeChunkTerrain");
        terrainGenerator.RasterizeChunkTerrain(generation, *this);
    }

    StructureGenerationContext structureContext{
        .chunkCoord = {coord.x, coord.z},
        .chunkOrigin = position,
        .terrainGenerator = &terrainGenerator,
        .terrainScaffold = &generation.columnScaffold,
        .terrainFeatures = &generation.featureInstances,
        .terrainAppearance = &generation.appearanceBuffer
    };
    std::vector<StructureBlockEdit> edits{};
    {
        ZoneScopedN("ChunkData::GenerateStructures");
        edits = StructureRegistry::instance().generate_overlapping(structureContext);
    }
    {
        ZoneScopedN("ChunkData::ApplyStructureEdits");
        apply_structure_edits(edits);
    }

    const DecorationGenerationContext decorationContext{
        .chunkOrigin = position,
        .terrainGenerator = &terrainGenerator,
        .terrainScaffold = &generation.columnScaffold,
        .terrainAppearance = &generation.appearanceBuffer,
        .chunkData = this
    };
    {
        ZoneScopedN("ChunkData::GenerateDecorations");
        voxelDecorations = DecorationRegistry::instance().generate_for_chunk(decorationContext);
    }
    {
        ZoneScopedN("ChunkData::CommitAppearanceBuffer");
        if (!generation.appearanceBuffer.voxels.empty())
        {
            terrainAppearance = std::make_shared<AppearanceBuffer>(std::move(generation.appearanceBuffer));
        }
        else
        {
            terrainAppearance.reset();
        }
    }
}

void ChunkData::apply_structure_edits(const std::span<const StructureBlockEdit> edits)
{
    ZoneScopedN("ChunkData::ApplyStructureEditsImpl");
    for (const StructureBlockEdit& edit : edits)
    {
        if (!contains_world_position(edit.worldPosition))
        {
            continue;
        }

        const glm::ivec3 localPos = to_local_position(edit.worldPosition);
        if (Chunk::is_outside_chunk(localPos, voxelWidth, voxelHeight))
        {
            continue;
        }

        blocks[localPos.x][localPos.y][localPos.z] = edit.block;
    }
}

bool ChunkData::contains_world_position(const glm::ivec3& worldPos) const
{
    return worldPos.x >= position.x &&
        worldPos.x < position.x + voxelWidth &&
        worldPos.z >= position.y &&
        worldPos.z < position.y + voxelWidth &&
        worldPos.y >= 0 &&
        worldPos.y < voxelHeight;
}

glm::ivec3 ChunkData::to_local_position(const glm::ivec3& worldPos) const
{
    return {
        worldPos.x - position.x,
        worldPos.y,
        worldPos.z - position.y
    };
}

ChunkMeshData::~ChunkMeshData()
{
    render::enqueue_mesh_release(std::move(mesh));
    render::enqueue_mesh_release(std::move(waterMesh));
    render::enqueue_mesh_release(std::move(glowMesh));
}

Chunk::Chunk(const ChunkCoord coord, const int chunkVoxelWidth, const int chunkVoxelHeight) :
    _data(std::make_shared<ChunkData>(
        coord,
        glm::ivec2(coord.x * chunkVoxelWidth, coord.z * chunkVoxelWidth),
        chunkVoxelWidth,
        chunkVoxelHeight)),
    _meshData(std::make_shared<ChunkMeshData>())
{
}

Chunk::~Chunk()
{
}

glm::ivec3 Chunk::get_world_pos(const glm::ivec3& localPos) const
{
    return { localPos.x + _data->position.x, localPos.y, localPos.z + _data->position.y };
}

std::optional<Direction> Chunk::get_chunk_direction(const glm::ivec3& localPos, const int chunkVoxelWidth)
{
    const auto x = localPos.x >= chunkVoxelWidth ? 1 : (localPos.x < 0 ? -1 : 0);
    const auto z = localPos.z >= chunkVoxelWidth ? 1 : (localPos.z < 0 ? -1 : 0);

    if (x == 0 && z == 1) {
        return NORTH;
    }
    if (x == 0 && z == -1) {
        return SOUTH;
    }
    if (x == -1 && z == 0) {
        return EAST;
    }
    if (x == 1 && z == 0) {
        return WEST;
    }
    if (x == -1 && z == 1) {
        return NORTH_EAST;
    }
    if (x == 1 && z == 1) {
        return NORTH_WEST;
    }
    if (x == -1 && z == -1) {
        return SOUTH_EAST;
    }
    if (x == 1 && z == -1) {
        return SOUTH_WEST;
    }

    return std::nullopt;
}
