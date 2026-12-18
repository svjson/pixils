find_package(roo-package REQUIRED)

add_library(pixils_tilemap_roo_native SHARED
  native/src/native_package.cpp
  native/src/binding/render_namespace.cpp
  native/src/binding/projection_namespace.cpp
  native/src/binding/query_namespace.cpp
  native/src/render/tilemap.cpp
  native/src/render/tile.cpp
  native/src/render/tile_lookup.cpp
  native/src/render/viewport.cpp
  native/src/render/viewport_compositor.cpp
  native/src/render/grid.cpp
  native/src/projection/tilemap.cpp
  native/src/projection/layer.cpp
  native/src/projection/transition.cpp
  native/src/projection/terrain_rule.cpp
  native/src/projection/terrain_set.cpp
  native/src/projection/substitution.cpp
  native/src/projection/live_base.cpp
  native/src/query/layer_cells.cpp
)

target_include_directories(pixils_tilemap_roo_native
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/native/src
)

set_target_properties(pixils_tilemap_roo_native PROPERTIES
  OUTPUT_NAME pixils-tilemap-native
  BUILD_RPATH "$<TARGET_FILE_DIR:pixils_shared>"
  INSTALL_RPATH "$ORIGIN/../../../../../lib"
)

target_link_libraries(pixils_tilemap_roo_native
  PUBLIC
    pixils_shared
    Roo::roo_shared
    Roo::package_shared
)

if(NOT ANDROID)
  add_custom_command(TARGET pixils_tilemap_roo_native POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/native
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:pixils_tilemap_roo_native>
            ${CMAKE_CURRENT_SOURCE_DIR}/native/$<TARGET_FILE_NAME:pixils_tilemap_roo_native>
    COMMENT "Copying Pixils tilemap native package artifact into lib/pixils-tilemap/native"
  )
endif()

install(DIRECTORY src/
  DESTINATION share/roo/pkg/pixils-tilemap/src
  FILES_MATCHING
    PATTERN "*.roo"
    PATTERN "*.lspl"
)

install(FILES package.edn
  DESTINATION share/roo/pkg/pixils-tilemap
)

install(TARGETS pixils_tilemap_roo_native
  LIBRARY DESTINATION share/roo/pkg/pixils-tilemap/native
  RUNTIME DESTINATION share/roo/pkg/pixils-tilemap/native
)
