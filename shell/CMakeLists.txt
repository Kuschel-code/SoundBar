# soundbar.exe – the SoundBar window: Win32 + WebView2 showing the engine's web UI (architecture.md 3.2).
include(FetchContent)
FetchContent_Declare(sb_dep_webview2
  URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40
  DOWNLOAD_NAME webview2.zip
  SOURCE_SUBDIR _no_cmake)
FetchContent_MakeAvailable(sb_dep_webview2)

add_executable(soundbar WIN32 main.cpp soundbar.rc)
target_include_directories(soundbar SYSTEM PRIVATE "${sb_dep_webview2_SOURCE_DIR}/build/native/include")
target_link_libraries(soundbar PRIVATE sb_engine "${sb_dep_webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib"
  ws2_32 version shlwapi dwmapi)
string(REGEX MATCHALL "[0-9]+" sb_ver_parts "${SB_VERSION_CORE}")
list(GET sb_ver_parts 0 sb_ver_major)
list(GET sb_ver_parts 1 sb_ver_minor)
list(GET sb_ver_parts 2 sb_ver_patch)
target_compile_definitions(soundbar PRIVATE SB_VERSION_MAJOR=${sb_ver_major} SB_VERSION_MINOR=${sb_ver_minor}
  SB_VERSION_PATCH=${sb_ver_patch} SB_VERSION_STRING="${SB_VERSION}")
sb_warnings(soundbar)
install(TARGETS soundbar RUNTIME DESTINATION bin)
