# Unit tests of the core (doctest). Test data: tests/data (created with tests/data/make_vectors.py).

# Example audio module for the AppHost test
add_library(sb_example_module MODULE modules/example_module.c)
target_link_libraries(sb_example_module PRIVATE sb_sdk)
set_target_properties(sb_example_module PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)

add_executable(sb_tests
  test_main.cpp
  test_semver.cpp
  test_crypto.cpp
  test_model.cpp
  test_update.cpp
  test_catalog.cpp
  test_apphost.cpp
  test_i18n.cpp
  test_engine_core.cpp
  test_engine.cpp
  test_dj.cpp
  test_dsp.cpp
  test_dsp_tools.cpp
  test_recorder.cpp
  test_midi.cpp
  test_mqtt.cpp
  test_profiles.cpp)
target_link_libraries(sb_tests PRIVATE sb_core sb_engine sb_doctest sb_miniz)
target_compile_definitions(sb_tests PRIVATE
  SB_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
  SB_MODEL_DIR="${SB_MODEL_DIR}"
  SB_I18N_DIR="${PROJECT_SOURCE_DIR}/i18n"
  SB_TEST_MODULE="$<TARGET_FILE:sb_example_module>")
add_dependencies(sb_tests sb_example_module)
sb_warnings(sb_tests)

add_test(NAME sb_tests COMMAND sb_tests)

# C program that exercises the remote API against a running engine (CI smoke test)
add_executable(sb_remote_smoke remote_smoke.c)
target_link_libraries(sb_remote_smoke PRIVATE soundbar_remote sb_sdk)
