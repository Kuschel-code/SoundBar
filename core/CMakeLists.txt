# Portable core: data model, feature switches, SemVer, SHA-256, minisign, update logic,
# app catalog, app packages, AppHost and translations. Platform parts in platform_win.cpp / platform_posix.cpp.
add_library(sb_core STATIC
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
  src/catalog_client.cpp
  src/i18n.cpp
  src/resampler.cpp
  src/mixer.cpp
  src/param_store.cpp
  src/control.cpp
  src/mixer_binding.cpp
  src/websocket.cpp
  src/dsp.cpp
  src/recorder.cpp
  src/vban.cpp
  src/midi.cpp
  src/mqtt.cpp
  src/audio_file.cpp
  src/dsp_tone.cpp
  src/dsp_tools.cpp
  src/fft.cpp)

if(WIN32)
  target_sources(sb_core PRIVATE src/platform_win.cpp)
  target_link_libraries(sb_core PRIVATE winhttp bcrypt)
else()
  target_sources(sb_core PRIVATE src/platform_posix.cpp)
  target_link_libraries(sb_core PRIVATE ${CMAKE_DL_LIBS})
endif()

target_include_directories(sb_core PUBLIC include)
target_link_libraries(sb_core PUBLIC sb_json sb_sdk PRIVATE sb_monocypher sb_miniz)
target_compile_definitions(sb_core PRIVATE
  SB_VERSION="${SB_VERSION}"
  SB_DRIVER_VERSION="${SB_DRIVER_VERSION}"
  SB_CONTROL_PROTOCOL=${SB_CONTROL_PROTOCOL}
  SB_MODULE_ABI_VERSION=${SB_MODULE_ABI}
  SB_RELEASE_PUBKEY="${SB_RELEASE_PUBKEY}")
sb_warnings(sb_core)
