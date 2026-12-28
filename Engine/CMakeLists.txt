# Engine static library plus the shader/asset build steps.

file(RELATIVE_PATH VELA_SOURCE_ASSET_DIR "${CMAKE_SOURCE_DIR}" "${VELA_ASSETS_SOURCE_DIR}")
set(VELA_SOURCE_ASSET_DIR "${CMAKE_SOURCE_DIR}/${VELA_SOURCE_ASSET_DIR}")
file(TO_CMAKE_PATH "${VELA_SOURCE_ASSET_DIR}" VELA_SOURCE_ASSET_DIR)

file(GLOB_RECURSE VELA_SOURCES CONFIGURE_DEPENDS "src/Vela/*.cpp")

add_library(Vela STATIC ${VELA_SOURCES})

target_include_directories(Vela PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(Vela
    PUBLIC
        glm::glm
        nvrhi_vk
        nvrhi
        Vulkan::Headers
        Vela::VulkanLoader
        glfw
        lua::lua
        Jolt::Jolt
        vela_single_header
        json::json
        vela_imgui
        glad::glad
        Threads::Threads
        ${CMAKE_DL_LIBS}
)

target_compile_definitions(Vela
    PUBLIC
        VELA_ENABLE_ASSERTS=$<IF:$<CONFIG:Debug>,1,0>
        VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1
    PRIVATE
        VELA_SOURCE_ASSET_DIR="${VELA_SOURCE_ASSET_DIR}"
)

if(WIN32)
    target_compile_definitions(Vela PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

target_precompile_headers(Vela PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/VelaPch.h")

vela_apply_common_settings(Vela)
vela_enable_sanitizers(Vela)

vela_add_shader_target(VelaShadersCompiled)

add_dependencies(Vela VelaShadersCompiled VelaAssets)
