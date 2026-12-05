# kwtool – Entwickler-Werkzeug für Datenmodell, Signaturen, Versionen, Katalog und Update-Plan.
add_executable(kwtool main.cpp)
target_link_libraries(kwtool PRIVATE kw_core)
target_compile_definitions(kwtool PRIVATE KW_MODEL_DIR="${KW_MODEL_DIR}")
kw_warnings(kwtool)
install(TARGETS kwtool RUNTIME DESTINATION bin)
if(EXISTS "${KW_MODEL_DIR}/params.json")
  install(FILES "${KW_MODEL_DIR}/params.json" "${KW_MODEL_DIR}/features.json" "${KW_MODEL_DIR}/apps.json"
          DESTINATION model)
endif()
