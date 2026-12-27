file(GLOB VELA_TEST_SOURCES CONFIGURE_DEPENDS "src/*.cpp")

add_executable(VelaTests
    Framework/VelaTestRunner.cpp
    ${VELA_TEST_SOURCES})

target_include_directories(VelaTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Framework")

target_link_libraries(VelaTests PRIVATE Vela vela_editor)

vela_apply_common_settings(VelaTests)
vela_enable_sanitizers(VelaTests)

add_dependencies(VelaTests VelaAssets VelaShadersCompiled)

# The export tests package the scene with the real runtime (VelaRuntime, shipped as
# VelaPlayer), so it has to exist before the suite runs.
if(TARGET VelaRuntime)
    add_dependencies(VelaTests VelaRuntime)
endif()

add_test(NAME VelaTests COMMAND VelaTests --xml "${CMAKE_BINARY_DIR}/Testing/vela-tests.xml")
set_tests_properties(VelaTests PROPERTIES
    WORKING_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    TIMEOUT 900)
