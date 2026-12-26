add_executable(VelaEditor "src/Editor/Main.cpp")

target_link_libraries(VelaEditor PRIVATE Vela vela_imgui vela_imguizmo)

vela_apply_common_settings(VelaEditor)

add_dependencies(VelaEditor VelaAssets VelaShadersCompiled)

set_target_properties(VelaEditor PROPERTIES OUTPUT_NAME "VelaEditor")
