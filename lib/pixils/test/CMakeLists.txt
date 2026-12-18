
include(GoogleTest)

find_package(sdl3_mock REQUIRED)

get_filename_component(PIXILS_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(PIXILS_TEST_ROO_PACKAGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/roo")
set(PIXILS_RUNNER_PACKAGE_DIR "${PIXILS_REPO_ROOT}/lib/pixils-runner")
set(PIXILS_TEST_PACKAGE_DIR "${PIXILS_REPO_ROOT}/lib/pixils-test")
set(PIXILS_ROO_LOCAL_PACKAGE_ROOT "${PIXILS_REPO_ROOT}/../roo-lang/pkg")
set(PIXILS_ROO_INSTALLED_PACKAGE_ROOT "$ENV{HOME}/.local/share/roo/pkg")
find_program(ROO_EXECUTABLE NAMES roo REQUIRED)

file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
list(FILTER TEST_SOURCES EXCLUDE REGEX "/virtual_gamepad_test\\.cpp$")

add_executable(testpixils ${TEST_SOURCES})
add_dependencies(testpixils pixils_roo_native pixils_runner_roo_native)

set_target_properties(testpixils PROPERTIES
  BUILD_RPATH "$<TARGET_FILE_DIR:pixils_roo_native>"
  BUILD_RPATH_USE_LINK_PATH ON
)

target_include_directories(testpixils
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)

target_link_libraries(testpixils
  gtest
  gmock
  pixils_objects
  pixils_clipper2
  Roo::package_shared
  sdl3_mock::sdl3_mock
  Roo::roo_shared
)

target_compile_definitions(testpixils
  PRIVATE
    SDL_ENABLE_OLD_NAMES
    SDL_INTERNAL
    PIXILS_RUNNER_PACKAGE_DIR="${PIXILS_RUNNER_PACKAGE_DIR}"
    PIXILS_TEST_PACKAGE_DIR="${PIXILS_TEST_PACKAGE_DIR}"
    PIXILS_ROO_LOCAL_PACKAGE_ROOT="${PIXILS_ROO_LOCAL_PACKAGE_ROOT}"
    PIXILS_ROO_INSTALLED_PACKAGE_ROOT="${PIXILS_ROO_INSTALLED_PACKAGE_ROOT}"
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_compile_definitions(testpixils PRIVATE PIXILS_SDL_LIFECYCLE_WRAP)
  target_link_options(testpixils PRIVATE
    -Wl,--wrap=SDL_Init
    -Wl,--wrap=SDL_CreateWindow
    -Wl,--wrap=SDL_CreateRenderer
    -Wl,--wrap=SDL_SetRenderTarget
    -Wl,--wrap=SDL_DestroyTexture
    -Wl,--wrap=SDL_DestroyRenderer
    -Wl,--wrap=SDL_DestroyWindow
    -Wl,--wrap=SDL_Quit
    -Wl,--wrap=SDL_QuitSubSystem
    -Wl,--wrap=MIX_Init
    -Wl,--wrap=MIX_CreateMixerDevice
    -Wl,--wrap=MIX_DestroyTrack
    -Wl,--wrap=MIX_DestroyMixer
    -Wl,--wrap=MIX_Quit
  )
endif()

gtest_discover_tests(testpixils
  WORKING_DIRECTORY "${PIXILS_REPO_ROOT}"
  PROPERTIES
    LABELS core
)

add_executable(test_virtual_gamepad
  tests/main.cpp
  tests/virtual_gamepad_test.cpp
  ../src/virtual_gamepad.cpp
)
target_include_directories(test_virtual_gamepad PRIVATE ../include)
target_link_libraries(test_virtual_gamepad PRIVATE gtest SDL3::SDL3)
gtest_discover_tests(test_virtual_gamepad
  PROPERTIES
    LABELS core
)

add_test(
  NAME pixils_roo_proof
  COMMAND "${ROO_EXECUTABLE}" proof
)
set_tests_properties(pixils_roo_proof
  PROPERTIES
    LABELS core
    WORKING_DIRECTORY "${PIXILS_TEST_ROO_PACKAGE_DIR}"
)
