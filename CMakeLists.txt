# SoundBar – build for Windows, macOS and Linux. The Windows desktop shell and driver are platform-specific.
#
#   cmake -S . -B build                       (Windows: -A x64; Linux: -G Ninja -DCMAKE_BUILD_TYPE=Debug)
#   cmake --build build
#   ctest --test-dir build --output-on-failure
#
# Versions come from version.json, the data model from model/ (Python ≥ 3.11 at configure time).
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.json" SB_VERSION_JSON)
string(JSON SB_VERSION GET "${SB_VERSION_JSON}" app)
string(JSON SB_DRIVER_VERSION GET "${SB_VERSION_JSON}" driver)
string(JSON SB_CONTROL_PROTOCOL GET "${SB_VERSION_JSON}" control_protocol)
string(JSON SB_MODULE_ABI GET "${SB_VERSION_JSON}" module_abi)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" SB_VERSION_CORE "${SB_VERSION}")

project(SoundBar VERSION ${SB_VERSION_CORE} LANGUAGES C CXX)

option(SB_BUILD_TESTS "Build the tests" ON)
option(SB_BUILD_TOOLS "Build sbtool" ON)
option(SB_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
# Steinberg ASIO SDK (folder with common/iasiodrv.h; tools/asio/fetch_sdk.ps1). Empty = build without ASIO.
set(SB_ASIO_SDK "$ENV{SB_ASIO_SDK}" CACHE PATH "Steinberg ASIO SDK folder")
set(SB_WITH_ASIO OFF)
if(WIN32 AND SB_ASIO_SDK AND EXISTS "${SB_ASIO_SDK}/common/iasiodrv.h")
  set(SB_WITH_ASIO ON)
  message(STATUS "ASIO SDK: ${SB_ASIO_SDK}")
endif()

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

# Data model as JSON (params.json, features.json, apps.json) for sbtool and the tests
set(SB_MODEL_DIR "${CMAKE_BINARY_DIR}/generated")
find_package(Python3 3.11 COMPONENTS Interpreter)
if(Python3_FOUND)
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/model/generate.py" --no-docs --quiet --out "${SB_MODEL_DIR}"
    RESULT_VARIABLE sb_gen_result)
  if(NOT sb_gen_result EQUAL 0)
    message(FATAL_ERROR "model/generate.py failed")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/model/parameters.toml" "${CMAKE_SOURCE_DIR}/model/features.toml" "${CMAKE_SOURCE_DIR}/model/apps.toml")
else()
  message(WARNING "Python ≥ 3.11 not found – model tests are skipped")
endif()

# Public release key (minisign) – built into the updater and the App Manager
set(SB_RELEASE_PUBKEY "")
if(EXISTS "${CMAKE_SOURCE_DIR}/keys/soundbar-release.pub")
  file(STRINGS "${CMAKE_SOURCE_DIR}/keys/soundbar-release.pub" sb_pub_lines)
  list(LENGTH sb_pub_lines sb_pub_count)
  if(sb_pub_count GREATER 1)
    list(GET sb_pub_lines 1 SB_RELEASE_PUBKEY)
  endif()
endif()
if(SB_RELEASE_PUBKEY STREQUAL "")
  message(WARNING "keys/soundbar-release.pub is missing – updates and the catalog cannot be verified")
endif()

add_subdirectory(sdk)
add_subdirectory(core)
add_subdirectory(engine)
add_subdirectory(remote)
if(WIN32)
  add_subdirectory(shell)
  add_subdirectory(helper)
  if(SB_WITH_ASIO)
    add_subdirectory(asio)
  endif()
elseif(APPLE)
  enable_language(OBJCXX)
  add_executable(soundbar-window shell/portable-window.mm)
  target_compile_options(soundbar-window PRIVATE -fobjc-arc)
  target_link_libraries(soundbar-window PRIVATE "-framework AppKit" "-framework WebKit")
  install(TARGETS soundbar-window RUNTIME DESTINATION bin)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  install(PROGRAMS shell/portable-window.js DESTINATION bin RENAME soundbar-window)
endif()
if(SB_BUILD_TOOLS)
  add_subdirectory(tools/sbtool)
endif()
if(SB_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

install(FILES LICENSE version.json DESTINATION .)
# English base strings; other languages come from the language pack app (docs/i18n.md)
install(FILES i18n/en.json DESTINATION lang)
install(FILES keys/soundbar-release.pub DESTINATION keys OPTIONAL)
