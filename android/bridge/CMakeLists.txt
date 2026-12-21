cmake_minimum_required(VERSION 3.20)

project(pixils_android_bridge LANGUAGES C CXX)

find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3)
find_package(roo REQUIRED)
find_package(roo-package REQUIRED)

if(NOT ANDROID)
  message(FATAL_ERROR "The Pixils Android bridge requires an Android toolchain")
endif()
if(NOT DEFINED GAME_LIBRARY OR NOT EXISTS "${GAME_LIBRARY}")
  message(FATAL_ERROR "GAME_LIBRARY must name a built Roo application library")
endif()

add_library(roo_application SHARED IMPORTED)
set_target_properties(roo_application PROPERTIES IMPORTED_LOCATION "${GAME_LIBRARY}")

add_library(main SHARED main.cpp asset_file_system.cpp storage_file_system.cpp)
target_compile_features(main PRIVATE cxx_std_20)
target_link_libraries(main PRIVATE roo_application SDL3::SDL3 Roo::roo_shared
                                   Roo::package_shared android)
