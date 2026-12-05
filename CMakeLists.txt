# KlangWerk 2 – Build (Windows + Linux). Linux baut Kern, Werkzeuge und Tests; Engine/UI/Treiber nur Windows.
#
#   cmake -S . -B build                       (Windows: -A x64; Linux: -G Ninja -DCMAKE_BUILD_TYPE=Debug)
#   cmake --build build
#   ctest --test-dir build --output-on-failure
#
# Versionen kommen aus version.json, das Datenmodell aus model/ (Python ≥ 3.11 zur Konfigurationszeit).
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.json" KW_VERSION_JSON)
string(JSON KW_VERSION GET "${KW_VERSION_JSON}" app)
string(JSON KW_DRIVER_VERSION GET "${KW_VERSION_JSON}" driver)
string(JSON KW_CONTROL_PROTOCOL GET "${KW_VERSION_JSON}" control_protocol)
string(JSON KW_MODULE_ABI GET "${KW_VERSION_JSON}" module_abi)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" KW_VERSION_CORE "${KW_VERSION}")

project(KlangWerk VERSION ${KW_VERSION_CORE} LANGUAGES C CXX)

option(KW_BUILD_TESTS "Tests bauen" ON)
option(KW_BUILD_TOOLS "kwtool bauen" ON)
option(KW_WARNINGS_AS_ERRORS "Warnungen als Fehler behandeln" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
  add_compile_options(/utf-8 /permissive- /Zc:__cplusplus)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

include(cmake/Dependencies.cmake)
include(cmake/Warnings.cmake)

# Datenmodell als JSON (params.json, features.json, apps.json) für kwtool und Tests
set(KW_MODEL_DIR "${CMAKE_BINARY_DIR}/generated")
find_package(Python3 3.11 COMPONENTS Interpreter)
if(Python3_FOUND)
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/model/generate.py" --no-docs --quiet --out "${KW_MODEL_DIR}"
    RESULT_VARIABLE kw_gen_result)
  if(NOT kw_gen_result EQUAL 0)
    message(FATAL_ERROR "model/generate.py ist fehlgeschlagen")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/model/parameters.toml" "${CMAKE_SOURCE_DIR}/model/features.toml" "${CMAKE_SOURCE_DIR}/model/apps.toml")
else()
  message(WARNING "Python ≥ 3.11 nicht gefunden – Modell-Tests werden übersprungen")
endif()

# Öffentlicher Release-Schlüssel (minisign) – wird in Updater und App-Manager eingebaut
set(KW_RELEASE_PUBKEY "")
if(EXISTS "${CMAKE_SOURCE_DIR}/keys/klangwerk-release.pub")
  file(STRINGS "${CMAKE_SOURCE_DIR}/keys/klangwerk-release.pub" kw_pub_lines)
  list(LENGTH kw_pub_lines kw_pub_count)
  if(kw_pub_count GREATER 1)
    list(GET kw_pub_lines 1 KW_RELEASE_PUBKEY)
  endif()
endif()
if(KW_RELEASE_PUBKEY STREQUAL "")
  message(WARNING "keys/klangwerk-release.pub fehlt – Updates und Katalog können nicht geprüft werden")
endif()

add_subdirectory(sdk)
add_subdirectory(core)
if(KW_BUILD_TOOLS)
  add_subdirectory(tools/kwtool)
endif()
if(KW_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

install(FILES version.json DESTINATION .)
install(FILES keys/klangwerk-release.pub DESTINATION keys OPTIONAL)
