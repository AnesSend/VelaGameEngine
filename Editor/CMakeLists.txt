file(GLOB_RECURSE VELA_EDITOR_SOURCES CONFIGURE_DEPENDS "src/Editor/*.cpp")
list(REMOVE_ITEM VELA_EDITOR_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/Editor/Main.cpp")

# The editor application lives in a static library so the tests can drive it headlessly.
add_library(vela_editor STATIC ${VELA_EDITOR_SOURCES})

target_include_directories(vela_editor PUBLIC "src/Editor")

target_link_libraries(vela_editor PUBLIC Vela vela_imgui vela_imguizmo)

vela_apply_common_settings(vela_editor)

add_executable(VelaEditor src/Editor/Main.cpp)
target_link_libraries(VelaEditor PRIVATE vela_editor)
vela_apply_common_settings(VelaEditor)

add_dependencies(VelaEditor VelaAssets VelaShadersCompiled)

set_target_properties(VelaEditor PROPERTIES OUTPUT_NAME "VelaEditor")
