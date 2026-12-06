# soundbar_asio64.dll – virtual ASIO driver (needs the Steinberg ASIO SDK headers, SB_ASIO_SDK).
add_library(soundbar_asio SHARED soundbar_asio.cpp soundbar_asio.def)
set_target_properties(soundbar_asio PROPERTIES OUTPUT_NAME "soundbar_asio64" PREFIX "")
target_include_directories(soundbar_asio SYSTEM PRIVATE "${SB_ASIO_SDK}/common")
target_link_libraries(soundbar_asio PRIVATE sb_sdk ole32 winmm shell32 advapi32)
sb_warnings(soundbar_asio)
install(TARGETS soundbar_asio RUNTIME DESTINATION bin)
