# sbtool – developer tool for the data model, signatures, versions, catalog and update plan.
add_executable(sbtool main.cpp engine_client.cpp)
target_link_libraries(sbtool PRIVATE sb_core sb_engine)
target_compile_definitions(sbtool PRIVATE SB_MODEL_DIR="${SB_MODEL_DIR}")
sb_warnings(sbtool)
install(TARGETS sbtool RUNTIME DESTINATION bin)
if(EXISTS "${SB_MODEL_DIR}/params.json")
  install(FILES "${SB_MODEL_DIR}/params.json" "${SB_MODEL_DIR}/features.json" "${SB_MODEL_DIR}/apps.json"
          DESTINATION model)
endif()
