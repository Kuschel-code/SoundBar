# Öffentliche Schnittstellen für Apps (C-ABI der Audio-Module).
add_library(kw_sdk INTERFACE)
target_include_directories(kw_sdk INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
install(DIRECTORY include/ DESTINATION sdk/include)
