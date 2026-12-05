# soundbar_remote – C API for other programs (sdk/include/soundbar/sb_remote.h).
add_library(soundbar_remote SHARED remote.cpp)
target_link_libraries(soundbar_remote PRIVATE sb_engine sb_sdk)
set_target_properties(soundbar_remote PROPERTIES CXX_VISIBILITY_PRESET hidden)
if(WIN32)
  set_target_properties(soundbar_remote PROPERTIES OUTPUT_NAME soundbar_remote64)
endif()
sb_warnings(soundbar_remote)
install(TARGETS soundbar_remote RUNTIME DESTINATION bin LIBRARY DESTINATION bin ARCHIVE DESTINATION sdk/lib)
