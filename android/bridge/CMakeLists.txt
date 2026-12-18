cmake_minimum_required(VERSION 3.20)

project(pixils_android_bridge LANGUAGES CXX)

if(NOT ANDROID)
  message(FATAL_ERROR "The Pixils Android bridge requires an Android toolchain")
endif()
if(NOT DEFINED GAME_LIBRARY OR NOT EXISTS "${GAME_LIBRARY}")
  message(FATAL_ERROR "GAME_LIBRARY must name a built Roo application library")
endif()

add_library(roo_application SHARED IMPORTED)
set_target_properties(roo_application PROPERTIES IMPORTED_LOCATION "${GAME_LIBRARY}")

add_library(main SHARED main.cpp)
target_link_libraries(main PRIVATE roo_application)
