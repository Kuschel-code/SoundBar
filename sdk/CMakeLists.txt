# Public interfaces for apps (C ABI of the audio modules).
add_library(sb_sdk INTERFACE)
target_include_directories(sb_sdk INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
install(DIRECTORY include/ DESTINATION sdk/include)
