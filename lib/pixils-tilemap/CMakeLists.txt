find_package(roo-package REQUIRED)

add_library(pixils_tilemap_roo_native SHARED
  src/native/native_package.cpp
  src/native/binding/render_namespace.cpp
  src/native/binding/projection_namespace.cpp
  src/native/binding/query_namespace.cpp
  src/native/render/tilemap.cpp
  src/native/render/tile.cpp
  src/native/render/tile_lookup.cpp
  src/native/render/viewport.cpp
  src/native/render/viewport_compositor.cpp
  src/native/render/grid.cpp
  src/native/projection/tilemap.cpp
  src/native/projection/layer.cpp
  src/native/projection/transition.cpp
  src/native/projection/terrain_rule.cpp
  src/native/projection/terrain_set.cpp
  src/native/projection/substitution.cpp
  src/native/projection/live_base.cpp
  src/native/query/layer_cells.cpp
)

target_include_directories(pixils_tilemap_roo_native
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/native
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

add_custom_command(TARGET pixils_tilemap_roo_native POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/native
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:pixils_tilemap_roo_native>
          ${CMAKE_CURRENT_SOURCE_DIR}/native/$<TARGET_FILE_NAME:pixils_tilemap_roo_native>
  COMMENT "Copying Pixils tilemap native package artifact into lib/pixils-tilemap/native"
)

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
