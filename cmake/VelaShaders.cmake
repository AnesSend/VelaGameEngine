# Shader compilation and asset staging.
#
# Vela ships GLSL sources under Assets/Shaders and compiles them to SPIR-V at
# build time with glslangValidator. NVRHI consumes the resulting .spv files.

find_program(VELA_GLSLANG_VALIDATOR NAMES glslangValidator glslang HINTS "$ENV{VULKAN_SDK}/bin" DOC "glslangValidator used to build Vela shaders")
if(NOT VELA_GLSLANG_VALIDATOR)
    message(FATAL_ERROR "glslangValidator was not found. Install glslang (e.g. 'apt install glslang-tools') or set VELA_GLSLANG_VALIDATOR.")
endif()

set(VELA_ASSETS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
set(VELA_ASSETS_BINARY_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Assets")

function(vela_add_shader_target target)
    file(GLOB_RECURSE shader_sources CONFIGURE_DEPENDS
        "${VELA_ASSETS_SOURCE_DIR}/Shaders/*.vert"
        "${VELA_ASSETS_SOURCE_DIR}/Shaders/*.frag"
        "${VELA_ASSETS_SOURCE_DIR}/Shaders/*.comp"
        "${VELA_ASSETS_SOURCE_DIR}/Shaders/*.geom")

    # Shaders/GL holds the OpenGL sources: the GL backend compiles GLSL 4.00 text at
    # runtime (the Intel Ivy Bridge driver has no SPIR-V), so they are staged as
    # assets but must not go through glslangValidator.
    list(FILTER shader_sources EXCLUDE REGEX "/Shaders/GL/")

    set(spirv_outputs "")
    foreach(shader ${shader_sources})
        file(RELATIVE_PATH relative "${VELA_ASSETS_SOURCE_DIR}/Shaders" "${shader}")
        set(output "${VELA_ASSETS_BINARY_DIR}/Shaders/${relative}.spv")
        get_filename_component(output_dir "${output}" DIRECTORY)
        add_custom_command(
            OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${output_dir}"
            COMMAND ${VELA_GLSLANG_VALIDATOR} -V --target-env vulkan1.2 "${shader}" -o "${output}"
            DEPENDS "${shader}" ${VELA_GLSLANG_VALIDATOR}
            COMMENT "Compiling shader ${relative}"
            VERBATIM)
        list(APPEND spirv_outputs "${output}")
    endforeach()

    add_custom_target(${target} ALL DEPENDS ${spirv_outputs})
    set_property(TARGET ${target} PROPERTY SPIRV_OUTPUTS "${spirv_outputs}")
endfunction()

# Stages every asset (scenes, models, textures, HDRI, scripts, audio) next to
# the executables. Shaders are compiled separately by vela_add_shader_target.
add_custom_target(VelaAssets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${VELA_ASSETS_BINARY_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${VELA_ASSETS_SOURCE_DIR}" "${VELA_ASSETS_BINARY_DIR}"
    COMMENT "Staging Vela assets"
    VERBATIM)
