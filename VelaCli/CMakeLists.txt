add_executable(VelaCli "src/VelaCli/Main.cpp")

target_link_libraries(VelaCli PRIVATE Vela)

vela_apply_common_settings(VelaCli)

add_dependencies(VelaCli VelaAssets VelaShadersCompiled)
