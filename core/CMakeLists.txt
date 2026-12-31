add_library(darkroom_core STATIC src/profiles.cpp src/engine.cpp)
target_include_directories(darkroom_core PUBLIC src ${CMAKE_SOURCE_DIR}/third_party)
add_library(darkroom_decoder STATIC src/decoder.cpp)
target_include_directories(darkroom_decoder PUBLIC src ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(darkroom_decoder PRIVATE raw)

if(EMSCRIPTEN)
  add_executable(darkroom_wasm wasm/bindings.cpp)
  target_link_libraries(darkroom_wasm PRIVATE darkroom_core darkroom_decoder raw)
  set_target_properties(darkroom_wasm PROPERTIES OUTPUT_NAME darkroom SUFFIX .mjs)
  target_link_options(darkroom_wasm PRIVATE -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=worker
    -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=2GB -sSTACK_SIZE=1MB
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString,stringToNewUTF8
    -sEXPORTED_FUNCTIONS=_malloc,_free)
else()
  add_executable(darkroom cli/main.cpp)
  target_link_libraries(darkroom PRIVATE darkroom_core darkroom_decoder raw)
  enable_testing()
  add_executable(test_core tests/test_core.cpp)
  target_link_libraries(test_core PRIVATE darkroom_core)
  add_executable(test_decoder tests/test_decoder.cpp)
  target_link_libraries(test_decoder PRIVATE darkroom_decoder raw)
endif()
