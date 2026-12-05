# Unit-Tests des Kerns (doctest). Testdaten: tests/data (erzeugt mit tests/data/make_vectors.py).

# Beispiel-Audio-Modul für den AppHost-Test
add_library(kw_example_module MODULE modules/example_module.c)
target_link_libraries(kw_example_module PRIVATE kw_sdk)
set_target_properties(kw_example_module PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)

add_executable(kw_tests
  test_main.cpp
  test_semver.cpp
  test_crypto.cpp
  test_model.cpp
  test_update.cpp
  test_catalog.cpp
  test_apphost.cpp)
target_link_libraries(kw_tests PRIVATE kw_core kw_doctest kw_miniz)
target_compile_definitions(kw_tests PRIVATE
  KW_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
  KW_MODEL_DIR="${KW_MODEL_DIR}"
  KW_TEST_MODULE="$<TARGET_FILE:kw_example_module>")
add_dependencies(kw_tests kw_example_module)
kw_warnings(kw_tests)

add_test(NAME kw_tests COMMAND kw_tests)
