# Third-party libraries (docs/architecture.md, E8). Pinned versions; source only, no foreign CMake projects
# in the build (SOURCE_SUBDIR deliberately points nowhere) so their CMake settings change nothing.
include(FetchContent)
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(sb_dep_doctest
  URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
  SOURCE_SUBDIR _no_cmake)
FetchContent_Declare(sb_dep_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  SOURCE_SUBDIR _no_cmake)
FetchContent_Declare(sb_dep_monocypher
  URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz
  SOURCE_SUBDIR _no_cmake)
FetchContent_Declare(sb_dep_miniz
  URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
  SOURCE_SUBDIR _no_cmake)
FetchContent_MakeAvailable(sb_dep_doctest sb_dep_json sb_dep_monocypher sb_dep_miniz)

# nlohmann/json (MIT) – header only
add_library(sb_json INTERFACE)
target_include_directories(sb_json SYSTEM INTERFACE "${sb_dep_json_SOURCE_DIR}/single_include")

# doctest (MIT) – header only
add_library(sb_doctest INTERFACE)
target_include_directories(sb_doctest SYSTEM INTERFACE "${sb_dep_doctest_SOURCE_DIR}")

# Monocypher (BSD-2/CC0) – BLAKE2b and Ed25519 for minisign
add_library(sb_monocypher STATIC
  "${sb_dep_monocypher_SOURCE_DIR}/src/monocypher.c"
  "${sb_dep_monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c")
target_include_directories(sb_monocypher SYSTEM PUBLIC
  "${sb_dep_monocypher_SOURCE_DIR}/src"
  "${sb_dep_monocypher_SOURCE_DIR}/src/optional")

# miniz (MIT) – reads .sbapp packages (ZIP)
add_library(sb_miniz STATIC "${sb_dep_miniz_SOURCE_DIR}/miniz.c")
target_include_directories(sb_miniz SYSTEM PUBLIC "${sb_dep_miniz_SOURCE_DIR}")
if(MSVC)
  target_compile_options(sb_monocypher PRIVATE /W0)
  target_compile_options(sb_miniz PRIVATE /W0)
else()
  target_compile_options(sb_monocypher PRIVATE -w)
  target_compile_options(sb_miniz PRIVATE -w)
endif()
