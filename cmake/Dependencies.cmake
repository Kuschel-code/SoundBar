# Drittbibliotheken (docs/architektur.md, E8). Feste Versionen; nur Quelltext, keine fremden CMake-Projekte
# im Build (SOURCE_SUBDIR zeigt absichtlich ins Leere), damit deren CMake-Einstellungen nichts verändern.
include(FetchContent)
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(kw_dep_doctest
  URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
  SOURCE_SUBDIR _kein_cmake)
FetchContent_Declare(kw_dep_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  SOURCE_SUBDIR _kein_cmake)
FetchContent_Declare(kw_dep_monocypher
  URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz
  SOURCE_SUBDIR _kein_cmake)
FetchContent_Declare(kw_dep_miniz
  URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
  SOURCE_SUBDIR _kein_cmake)
FetchContent_MakeAvailable(kw_dep_doctest kw_dep_json kw_dep_monocypher kw_dep_miniz)

# nlohmann/json (MIT) – nur Header
add_library(kw_json INTERFACE)
target_include_directories(kw_json SYSTEM INTERFACE "${kw_dep_json_SOURCE_DIR}/single_include")

# doctest (MIT) – nur Header
add_library(kw_doctest INTERFACE)
target_include_directories(kw_doctest SYSTEM INTERFACE "${kw_dep_doctest_SOURCE_DIR}")

# Monocypher (BSD-2/CC0) – BLAKE2b und Ed25519 für minisign
add_library(kw_monocypher STATIC
  "${kw_dep_monocypher_SOURCE_DIR}/src/monocypher.c"
  "${kw_dep_monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c")
target_include_directories(kw_monocypher SYSTEM PUBLIC
  "${kw_dep_monocypher_SOURCE_DIR}/src"
  "${kw_dep_monocypher_SOURCE_DIR}/src/optional")

# miniz (MIT) – .kwapp-Pakete (ZIP) lesen
add_library(kw_miniz STATIC "${kw_dep_miniz_SOURCE_DIR}/miniz.c")
target_include_directories(kw_miniz SYSTEM PUBLIC "${kw_dep_miniz_SOURCE_DIR}")
if(MSVC)
  target_compile_options(kw_monocypher PRIVATE /W0)
  target_compile_options(kw_miniz PRIVATE /W0)
else()
  target_compile_options(kw_monocypher PRIVATE -w)
  target_compile_options(kw_miniz PRIVATE -w)
endif()
