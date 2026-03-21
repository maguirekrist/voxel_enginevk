include(GoogleTest)

add_executable(engine_tests
    engine_tests.cpp
    ../src/pch.h
    ../src/settings/game_settings.cpp
    ../src/game/world.cpp
    ../src/game/tree_structure_generator.cpp
    ../src/world/chunk_neighborhood.cpp
    ../src/world/chunk_lighting.cpp
    ../src/world/terrain_gen.cpp
)

target_include_directories(engine_tests
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

if (VOXEL_ENGINE_ENABLE_PCH)
    target_precompile_headers(engine_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/pch.h")
endif()

target_link_libraries(engine_tests
    PRIVATE
        gtest_main
        vkbootstrap
        libcuckoo
        vma
        glm
        tinyobjloader
        imgui
        spirv_reflect
        stb_image
        Vulkan::Vulkan
        sdl2
        FastNoise
        TracyClient
)

set_target_properties(engine_tests PROPERTIES
    FOLDER "Tests"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:engine_tests>"
    UNITY_BUILD ${VOXEL_ENGINE_ENABLE_UNITY_BUILD}
    UNITY_BUILD_BATCH_SIZE 8
)

gtest_discover_tests(engine_tests
    DISCOVERY_MODE PRE_TEST
)
