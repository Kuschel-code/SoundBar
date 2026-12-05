# Portabler Kern: Datenmodell, Funktionsschalter, SemVer, SHA-256, minisign, Update-Logik,
# App-Katalog, App-Pakete und AppHost. Plattformteile in platform_win.cpp / platform_posix.cpp.
add_library(kw_core STATIC
  src/build_info.cpp
  src/semver.cpp
  src/sha256.cpp
  src/base64.cpp
  src/minisign.cpp
  src/model.cpp
  src/features.cpp
  src/update.cpp
  src/install_state.cpp
  src/catalog.cpp
  src/app_package.cpp
  src/apphost.cpp
  src/catalog_client.cpp)

if(WIN32)
  target_sources(kw_core PRIVATE src/platform_win.cpp)
  target_link_libraries(kw_core PRIVATE winhttp bcrypt)
else()
  target_sources(kw_core PRIVATE src/platform_posix.cpp)
  target_link_libraries(kw_core PRIVATE ${CMAKE_DL_LIBS})
endif()

target_include_directories(kw_core PUBLIC include)
target_link_libraries(kw_core PUBLIC kw_json kw_sdk PRIVATE kw_monocypher kw_miniz)
target_compile_definitions(kw_core PRIVATE
  KW_VERSION="${KW_VERSION}"
  KW_DRIVER_VERSION="${KW_DRIVER_VERSION}"
  KW_CONTROL_PROTOCOL=${KW_CONTROL_PROTOCOL}
  KW_MODULE_ABI_VERSION=${KW_MODULE_ABI}
  KW_RELEASE_PUBKEY="${KW_RELEASE_PUBKEY}")
kw_warnings(kw_core)
