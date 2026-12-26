add_executable(VelaRuntime "src/Runtime/Main.cpp")

target_link_libraries(VelaRuntime PRIVATE Vela)

vela_apply_common_settings(VelaRuntime)

add_dependencies(VelaRuntime VelaAssets VelaShadersCompiled)

set_target_properties(VelaRuntime PROPERTIES OUTPUT_NAME "VelaPlayer")
