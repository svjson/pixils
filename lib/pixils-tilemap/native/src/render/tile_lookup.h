#ifndef PIXILS_TILEMAP__RENDER__TILE_LOOKUP_H
#define PIXILS_TILEMAP__RENDER__TILE_LOOKUP_H

#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief A tile definition and the references that selected it.
   *
   * The original cell reference and effective layer remain available to tile
   * substitution render options after lookup has selected the definition.
   */
  struct ResolvedTileRef
  {
    Roo::sptr_val tile;
    Roo::sptr_val tile_ref;
    Roo::sptr_val stack_ref;
    Roo::sptr_val layer;
    Roo::sptr_val substitution;
  };

  /**
   * @brief Resolve tile references for one render pass.
   *
   * Tilesets from the tilemap take precedence over option tilesets. Terrain
   * preview tiles are memoized for this lookup's lifetime, which is one
   * render pass. The lookup reads cell and layer maps when each cell is visited.
   */
  class TileLookup
  {
   public:
    /**
     * @brief Index the tilesets and terrain sets available to a render pass.
     *
     * @param tilemap Tilemap containing its own optional tilesets.
     * @param opts Render options containing optional tilesets, prepared tilesets,
     *   terrain sets, and tile substitutions.
     */
    TileLookup(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);

    /**
     * @brief Find all drawable definitions referenced by one layer cell.
     *
     * Tile-stack cells preserve reference order. Unsupported and unresolved
     * references contribute no definitions.
     *
     * @param layer Layer containing the cell and its reference kind.
     * @param cell A tile reference or an ordered tile-stack cell.
     * @return Definitions with their original references and effective layers.
     */
    std::vector<ResolvedTileRef> layer_cell_tiles(const Roo::sptr_val& layer,
                                                  const Roo::sptr_val& cell);

    /**
     * @brief Resolve a tile ID or numeric index in an indexed tileset.
     *
     * Prepared tilesets take precedence when provided. Numeric indices clamp
     * to the available tiles, matching tilemap rendering semantics.
     *
     * @param tileset Tileset ID.
     * @param tile_ref Tile ID or numeric index.
     * @return Tile definition, or nil if no tile matches.
     */
    Roo::sptr_val tile_definition(const Roo::sptr_val& tileset,
                                  const Roo::sptr_val& tile_ref) const;

   private:
    Roo::sptr_val raw_tile_definition(const Roo::sptr_val& tileset,
                                      const Roo::sptr_val& tile_ref) const;
    Roo::sptr_val terrain_tile(const Roo::sptr_val& terrain_set_id,
                               const Roo::sptr_val& terrain_ref);
    Roo::sptr_val substitution_for(const Roo::sptr_val& tile_ref) const;
    Roo::sptr_val tile_for_ref(const Roo::sptr_val& layer, const Roo::sptr_val& tile_ref);
    ResolvedTileRef resolve_tile_ref(const Roo::sptr_val& layer,
                                     const Roo::sptr_val& stack_ref);

    std::unordered_map<std::string, std::vector<Roo::sptr_val>> tiles_;
    std::unordered_map<std::string, std::unordered_map<std::string, Roo::sptr_val>> by_id_;
    Roo::sptr_val prepared_;
    std::unordered_map<std::string, Roo::sptr_val> terrain_sets_;
    std::unordered_map<std::string, Roo::sptr_val> terrain_tiles_;
    Roo::sptr_val substitutions_;
  };

  /**
   * @brief Resolve one tile reference for the native tile drawing API.
   *
   * Uses the same index and clamping semantics as tilemap rendering.
   *
   * @param tileset Tileset map with an ordered `:tiles` sequence.
   * @param tile_ref Tile ID or numeric index.
   * @return Resolved tile definition, or nil when no tile matches.
   */
  Roo::sptr_val resolve_tile(const Roo::sptr_val& tileset, const Roo::sptr_val& tile_ref);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDER__TILE_LOOKUP_H */
