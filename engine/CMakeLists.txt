# soundbar-engine – audio engine with device layer, mixer and local control server (architecture.md 3.1, 5).
add_library(sb_engine STATIC
  src/engine.cpp
  src/app_manager.cpp
  src/vban_io.cpp
  src/midi_io.cpp
  src/mqtt_client.cpp
  src/profiles.cpp
  src/hotkeys.cpp
  src/mp3_writer.cpp
  src/device_test.cpp
  src/serial_bridge.cpp
  src/vban_video.cpp
  src/server.cpp
  src/null_device.cpp
  src/wasapi_device.cpp
  src/mme_device.cpp
  src/asio_device.cpp
  src/virtual_asio_link.cpp
  src/app_capture.cpp
  src/now_playing.cpp
  src/recording_preview.cpp
  src/recording_capture.cpp
  src/updater.cpp
  src/autoeq.cpp
  src/auto_latency.cpp
  src/dj.cpp
  src/soundboard.cpp)
target_include_directories(sb_engine PUBLIC include)
target_link_libraries(sb_engine PUBLIC sb_core sb_sdk)
if(WIN32)
  target_link_libraries(sb_engine PUBLIC ws2_32 ole32 avrt winmm user32 mfplat mfreadwrite mfuuid dsound dxguid windowscodecs gdi32 mmdevapi dwmapi windowsapp shell32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(sb_engine PUBLIC Threads::Threads)
  if(APPLE)
    target_sources(sb_engine PRIVATE src/coreaudio_device.cpp)
    target_link_libraries(sb_engine PUBLIC "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(sb_engine PRIVATE src/alsa_device.cpp)
    target_link_libraries(sb_engine PRIVATE ${CMAKE_DL_LIBS})
  endif()
endif()
sb_warnings(sb_engine)

add_executable(soundbar-engine src/main.cpp)
target_link_libraries(soundbar-engine PRIVATE sb_engine)
target_compile_definitions(soundbar-engine PRIVATE SB_MODEL_DIR="${SB_MODEL_DIR}"
  SB_I18N_DIR="${PROJECT_SOURCE_DIR}/i18n" SB_UI_DIR="${PROJECT_SOURCE_DIR}/ui")
sb_warnings(soundbar-engine)
install(TARGETS soundbar-engine RUNTIME DESTINATION bin)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/ui/" DESTINATION ui OPTIONAL)
if(WIN32)
  install(FILES "${PROJECT_SOURCE_DIR}/tools/selftest/soundbar-selftest.ps1" DESTINATION bin)
endif()

if(SB_WITH_ASIO)
  target_compile_definitions(sb_engine PUBLIC SB_WITH_ASIO=1)
  target_include_directories(sb_engine SYSTEM PRIVATE "${SB_ASIO_SDK}/common")
endif()
