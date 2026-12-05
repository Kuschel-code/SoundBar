# soundbar-helper.exe – installer jobs that need administrator rights (driver install/remove).
add_executable(soundbar-helper main.cpp)
target_link_libraries(soundbar-helper PRIVATE setupapi newdev cfgmgr32)
set_target_properties(soundbar-helper PROPERTIES OUTPUT_NAME "soundbar-helper")
sb_warnings(soundbar-helper)
install(TARGETS soundbar-helper RUNTIME DESTINATION bin)
