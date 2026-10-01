#ifndef PIXILS_TILEMAP__BINDING__PROJECTION_NAMESPACE_H
#define PIXILS_TILEMAP__BINDING__PROJECTION_NAMESPACE_H

#include <roo/exec.h>
#include <roo/namespace.h>
#include <string_view>

namespace Pixils::Tilemap::Script
{
  inline constexpr std::string_view NS__PIXILS__TILEMAP__PROJECTION =
    "pixils.tilemap.projection";

  namespace Function
  {
    /*!
     * @brief Prepare a complete tilemap projection for rendering.
     *
     * Usage:
     * @code
     * (prepare-tilemap tilemap {:tilesets generated-tilesets})
     * @endcode
     *
     * Terrain, transition, and substitution rules are applied to produce
     * ordinary tile-reference layers suitable for rendering.
     *
     * | Arg     | Description                                    |
     * | ------- | ---------------------------------------------- |
     * | tilemap | Source tilemap map.                            |
     * | options | Optional source overrides and directives.      |
     *
     * @return A projected render map, or `nil` for an invalid tilemap.
     */
    FUNC(PrepareTilemap, prepare_tilemap);
    /*!
     * @brief Prepare a renderer-facing projection for a tilemap region.
     *
     * Usage:
     * @code
     * (prepare-region tilemap {:x 8 :y 4 :w 16 :h 12})
     * @endcode
     *
     * The requested source rectangle is clamped to map bounds. The result
     * records its source origin so it can be rendered in local coordinates.
     *
     * | Arg     | Description                                    |
     * | ------- | ---------------------------------------------- |
     * | tilemap | Source tilemap map.                            |
     * | rect    | Source-space rectangle map.                    |
     * | options | Optional source overrides and directives.      |
     *
     * @return A projected map for the clamped rectangle, or `nil`.
     */
    FUNC(PrepareRegion, prepare_region);
    /*!
     * @brief Report transition-mask resolution details for a tilemap.
     *
     * Usage:
     * @code
     * (transition-mask-diagnostics tilemap)
     * @endcode
     *
     * The result identifies matched transition outputs and unresolved mask
     * references without changing the source map.
     *
     * | Arg     | Description                            |
     * | ------- | -------------------------------------- |
     * | tilemap | Source tilemap map.                    |
     * | options | Optional transition source overrides.  |
     *
     * @return A diagnostic map, or `nil` for an invalid tilemap.
     */
    FUNC(TransitionMaskDiagnostics, native_transition_mask_diagnostics);
    /*!
     * @brief Derive the tile definition for one transition declaration.
     *
     * | Arg     | Description                                      |
     * | ------- | ------------------------------------------------ |
     * | request | Transition source, rule, mask, and position map. |
     *
     * @return The generated tile definition, or `nil` when it cannot resolve.
     */
    FUNC(TransitionTileDefinition, native_transition_tile_definition);
    /*!
     * @brief Derive the base map exposed beneath live overlay cells.
     *
     * Usage:
     * @code
     * (live-base-tilemap tilemap {:base-layer-id :ground
     *                             :masked-positions [{:x 4 :y 7}]})
     * @endcode
     *
     * Overlay cells selected by positions or tile refs are cleared while the
     * configured base layer and map properties are retained.
     *
     * | Arg     | Description                                      |
     * | ------- | ------------------------------------------------ |
     * | tilemap | Source tilemap map.                              |
     * | options | Base-layer selection, masking, and properties.   |
     *
     * @return The base projection, or `nil` for an invalid tilemap.
     */
    FUNC(LiveBaseTilemap, live_base_tilemap);
  } // namespace Function

  /**
   * @brief Bind renderer-facing tilemap projections as `pixils.tilemap.projection`.
   *
   * This namespace owns derivations of a source map for rendering and live
   * overlay composition; it does not perform drawing itself.
   */
  class ProjectionNamespace : public Roo::Namespace
  {
   public:
    ProjectionNamespace();
  };
} // namespace Pixils::Tilemap::Script

#endif /* PIXILS_TILEMAP__BINDING__PROJECTION_NAMESPACE_H */
