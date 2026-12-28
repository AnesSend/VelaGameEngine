# Third-party dependencies. Everything is vendored under ThirdParty/ so the
# engine builds reproducibly without network access.

set(VELA_THIRDPARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty")
set(VELA_THIRDPARTY_BINARY_DIR "${CMAKE_BINARY_DIR}/ThirdParty")

find_package(Threads REQUIRED)

# --- Vulkan headers (provides the Vulkan::Headers target NVRHI expects) ------
add_subdirectory("${VELA_THIRDPARTY_DIR}/Vulkan-Headers" "${VELA_THIRDPARTY_BINARY_DIR}/Vulkan-Headers" EXCLUDE_FROM_ALL)

# --- Vulkan loader -----------------------------------------------------------
find_library(VELA_VULKAN_LOADER_LIBRARY NAMES vulkan-1 vulkan HINTS "$ENV{VULKAN_SDK}/lib" "$ENV{VULKAN_SDK}/Lib")
if(NOT VELA_VULKAN_LOADER_LIBRARY)
    message(FATAL_ERROR "A Vulkan loader library was not found. Install the Vulkan runtime/SDK.")
endif()
add_library(vela_vulkan_loader INTERFACE)
target_link_libraries(vela_vulkan_loader INTERFACE "${VELA_VULKAN_LOADER_LIBRARY}")
add_library(Vela::VulkanLoader ALIAS vela_vulkan_loader)

# --- GLFW --------------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${VELA_THIRDPARTY_DIR}/glfw" "${VELA_THIRDPARTY_BINARY_DIR}/glfw" EXCLUDE_FROM_ALL)

# --- GLM ---------------------------------------------------------------------
add_library(vela_glm INTERFACE)
target_include_directories(vela_glm SYSTEM INTERFACE "${VELA_THIRDPARTY_DIR}/glm")
target_compile_definitions(vela_glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_ENABLE_EXPERIMENTAL GLM_FORCE_RADIANS)
add_library(glm::glm ALIAS vela_glm)

# --- NVRHI -------------------------------------------------------------------
set(NVRHI_WITH_VULKAN ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_NVAPI OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_RTXMU OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_AFTERMATH OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_VALIDATION ON CACHE BOOL "" FORCE)
set(NVRHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(NVRHI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(NVRHI_FETCH_VULKAN_HEADERS OFF CACHE BOOL "" FORCE)
add_subdirectory("${VELA_THIRDPARTY_DIR}/nvrhi" "${VELA_THIRDPARTY_BINARY_DIR}/nvrhi" EXCLUDE_FROM_ALL)

# NVRHI's static Vulkan backend relies on the Vulkan-Hpp dynamic dispatcher, whose
# storage has to live in exactly one translation unit. Placing it inside the NVRHI
# archive keeps static link order correct for every consumer.
if(TARGET nvrhi_vk)
    target_sources(nvrhi_vk PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Engine/Support/VulkanDispatch.cpp")
    target_compile_definitions(nvrhi_vk PUBLIC VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1)
endif()

# --- nlohmann/json -----------------------------------------------------------
add_library(vela_json INTERFACE)
target_include_directories(vela_json SYSTEM INTERFACE "${VELA_THIRDPARTY_DIR}/nlohmann-json")
add_library(json::json ALIAS vela_json)

# --- Lua ---------------------------------------------------------------------
file(GLOB VELA_LUA_SOURCES CONFIGURE_DEPENDS "${VELA_THIRDPARTY_DIR}/lua/*.c")
list(REMOVE_ITEM VELA_LUA_SOURCES
    "${VELA_THIRDPARTY_DIR}/lua/lua.c"
    "${VELA_THIRDPARTY_DIR}/lua/luac.c"
    "${VELA_THIRDPARTY_DIR}/lua/onelua.c")
add_library(vela_lua STATIC ${VELA_LUA_SOURCES})
target_include_directories(vela_lua SYSTEM PUBLIC "${VELA_THIRDPARTY_DIR}/lua")
# Lua only needs to know which platform layer to compile: POSIX on Linux and
# macOS, the Win32 layer on Windows. Defining the wrong one breaks <unistd.h>
# and <sys/wait.h> includes on MSVC.
if(WIN32)
    target_compile_definitions(vela_lua PUBLIC LUA_USE_WINDOWS)
else()
    target_compile_definitions(vela_lua PUBLIC LUA_USE_POSIX)
endif()
if(NOT MSVC)
    target_compile_options(vela_lua PRIVATE -w)
endif()
add_library(lua::lua ALIAS vela_lua)

# --- Jolt Physics ------------------------------------------------------------
# Jolt ships its own samples and tooling; the engine only needs the runtime
# library, so the sources are compiled here instead of adding its root project.
file(GLOB_RECURSE VELA_JOLT_SOURCES CONFIGURE_DEPENDS "${VELA_THIRDPARTY_DIR}/jolt/Jolt/*.cpp")
add_library(vela_jolt STATIC ${VELA_JOLT_SOURCES})
target_include_directories(vela_jolt SYSTEM PUBLIC "${VELA_THIRDPARTY_DIR}/jolt")
target_compile_features(vela_jolt PUBLIC cxx_std_17)
target_link_libraries(vela_jolt PUBLIC Threads::Threads)
target_compile_definitions(vela_jolt PUBLIC
    $<$<CONFIG:Debug>:JPH_ENABLE_ASSERTS>
    $<$<CONFIG:Debug>:JPH_DEBUG>)
if(MSVC)
    target_compile_options(vela_jolt PRIVATE /W0 /wd4701 /wd4702 /wd4267)
    target_compile_definitions(vela_jolt PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(vela_jolt PRIVATE -w)
endif()
add_library(Jolt::Jolt ALIAS vela_jolt)

# --- Single header libraries (miniaudio, cgltf, stb) -------------------------
add_library(vela_single_header STATIC
    "${VELA_THIRDPARTY_DIR}/single_header/miniaudio_impl.c"
    "${VELA_THIRDPARTY_DIR}/single_header/cgltf_impl.c"
    "${VELA_THIRDPARTY_DIR}/single_header/stb_impl.c")
target_include_directories(vela_single_header SYSTEM PUBLIC "${VELA_THIRDPARTY_DIR}/single_header")
if(UNIX AND NOT APPLE)
    target_link_libraries(vela_single_header PUBLIC ${CMAKE_DL_LIBS} m)
endif()

# --- glad (OpenGL 4.0 core loader) ------------------------------------------
# Generated by glad2, see ThirdParty/glad/README.md. Vendored because Windows
# only ships OpenGL 1.1 headers and the build must not need the network.
add_library(vela_glad STATIC "${VELA_THIRDPARTY_DIR}/glad/src/gl.c")
target_include_directories(vela_glad SYSTEM PUBLIC "${VELA_THIRDPARTY_DIR}/glad/include")
add_library(glad::glad ALIAS vela_glad)
if(NOT MSVC)
    target_compile_options(vela_glad PRIVATE -w)
else()
    target_compile_options(vela_glad PRIVATE /W0)
endif()

# --- Dear ImGui (docking) + ImGuizmo ----------------------------------------
add_library(vela_imgui STATIC
    "${VELA_THIRDPARTY_DIR}/imgui/imgui.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/imgui_draw.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/imgui_tables.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/imgui_widgets.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/imgui_demo.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/backends/imgui_impl_glfw.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/backends/imgui_impl_opengl3.cpp"
    "${VELA_THIRDPARTY_DIR}/imgui/backends/imgui_impl_vulkan.cpp")
target_include_directories(vela_imgui SYSTEM PUBLIC
    "${VELA_THIRDPARTY_DIR}/imgui"
    "${VELA_THIRDPARTY_DIR}/imgui/backends")
target_link_libraries(vela_imgui PUBLIC glfw Vulkan::Headers)
target_compile_definitions(vela_imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
if(NOT MSVC)
    target_compile_options(vela_imgui PRIVATE -w)
endif()

add_library(vela_imguizmo STATIC "${VELA_THIRDPARTY_DIR}/imguizmo/src/ImGuizmo.cpp")
target_include_directories(vela_imguizmo SYSTEM PUBLIC "${VELA_THIRDPARTY_DIR}/imguizmo/src")
target_link_libraries(vela_imguizmo PUBLIC vela_imgui glm::glm)
if(NOT MSVC)
    target_compile_options(vela_imguizmo PRIVATE -w)
endif()
