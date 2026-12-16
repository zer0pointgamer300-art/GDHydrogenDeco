cmake_minimum_required(VERSION 3.25)
project(HydrogenDeco VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Keep the model protocol and validation suite buildable without the game or SDK.
option(HYDROGEN_TESTS "Build native offline tests instead of the mod" OFF)
set(core src/deco_validator.cpp src/protocol.cpp src/persistent_engine.cpp src/png.cpp)
set(headers "${CMAKE_CURRENT_BINARY_DIR}/hydrogen-deps")
file(MAKE_DIRECTORY "${headers}")
function(verified_header name url digest)
  file(DOWNLOAD "${url}" "${headers}/${name}" EXPECTED_HASH "SHA256=${digest}" TLS_VERIFY ON)
endfunction()
verified_header(json.hpp
  https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
  aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)
verified_header(stb_image_write.h
  https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image_write.h
  5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b)

set(catalog "${CMAKE_CURRENT_SOURCE_DIR}/resources/gd22_object_catalog.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalog}")
file(READ "${catalog}" HYDROGEN_CATALOG)
configure_file(src/catalog.hpp.in "${headers}/catalog.hpp" @ONLY)

if(HYDROGEN_TESTS)
  enable_testing()
  add_executable(${PROJECT_NAME} tests/core.cpp ${core})
  add_test(NAME core COMMAND ${PROJECT_NAME} WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
else()
  if(NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set GEODE_SDK to the Geode 6.1.0 SDK directory")
  endif()
  add_subdirectory("$ENV{GEODE_SDK}" "${CMAKE_BINARY_DIR}/geode")
  add_library(${PROJECT_NAME} SHARED ${core}
    src/llm_client.cpp src/editor.cpp src/session.cpp src/ui/panels.cpp)
  setup_geode_mod(${PROJECT_NAME})
endif()
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${headers}")
