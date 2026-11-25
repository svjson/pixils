#ifndef PIXILS_TILEMAP__VIEWPORT_H
#define PIXILS_TILEMAP__VIEWPORT_H

#include <pixils/geom.h>

#include <optional>

namespace Pixils::Tilemap
{
  /** @brief Half-open cell interval visible along one map axis. */
  struct AxisRange
  {
    int start = 0;
    int end = 0;
  };

  /** @brief Visible cell intervals along both map axes. */
  struct RenderRanges
  {
    AxisRange x;
    AxisRange y;
  };

  /**
   * @brief Extra cells needed when tile drawings extend beyond their cells.
   *
   * The layer renderer discovers these amounts from tile definitions before
   * the viewport expands its visible ranges.
   */
  struct DrawRangePadding
  {
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
  };

  /** @brief Integer width and height of a tile or tile cell. */
  struct TileDim
  {
    int w = 16;
    int h = 16;
  };

  /**
   * @brief Geometry shared by one tilemap render pass.
   *
   * `offset` is the pixel pan position. `render_offset` also accounts for the
   * target rectangle's origin, so cell rectangles can be drawn in target
   * coordinates. `ranges` initially contains visible cells and may later be
   * expanded for drawings that cross cell boundaries.
   */
  struct Viewport
  {
    int map_width = 0;
    int map_height = 0;
    TileDim tile_size;
    double zoom = 1.0;
    Pixils::Rect target_rect{0, 0, 0, 0};
    bool has_target_rect = false;
    Pixils::Rect offset{0, 0, 0, 0};
    Pixils::Rect render_offset{0, 0, 0, 0};
    RenderRanges ranges;
  };

  /**
   * @brief Construct pass geometry from already-read native values.
   *
   * The offset is truncated to integer pixels, matching tile cell placement.
   * An absent target rectangle uses the full map extent for visible ranges.
   *
   * @param map_width Number of tile columns.
   * @param map_height Number of tile rows.
   * @param tile_size Unscaled cell dimensions.
   * @param zoom Render scale applied to cell dimensions.
   * @param offset Pixel pan position.
   * @param target_rect Optional target clip and coordinate origin.
   * @return Pass geometry with calculated visible ranges.
   */
  Viewport make_viewport(int map_width,
                         int map_height,
                         TileDim tile_size,
                         double zoom,
                         const Pixils::Point& offset,
                         const std::optional<Pixils::Rect>& target_rect);

  /**
   * @brief Return rounded, positive cell dimensions at the pass zoom.
   *
   * The integer dimensions match cell placement and visible-range culling.
   * Fractional render planning uses the unrounded dimensions separately.
   *
   * @param viewport Geometry for the current render pass.
   * @return Cell width and height, each at least one pixel.
   */
  TileDim scaled_tile_size(const Viewport& viewport);

  /**
   * @brief Return the unrounded scaled cell width.
   *
   * @param viewport Geometry for the current render pass.
   * @return Authored cell width multiplied by zoom.
   */
  double scaled_tile_width(const Viewport& viewport);

  /**
   * @brief Return the unrounded scaled cell height.
   *
   * @param viewport Geometry for the current render pass.
   * @return Authored cell height multiplied by zoom.
   */
  double scaled_tile_height(const Viewport& viewport);

  /**
   * @brief Report whether either scaled cell dimension is fractional.
   *
   * @param viewport Geometry for the current render pass.
   * @return True when fractional rendering is needed for either axis.
   */
  bool has_fractional_scaled_tile_size(const Viewport& viewport);

  /**
   * @brief Find a zoom whose scaled cell dimensions are integral.
   *
   * The fractional rendering path uses this zoom for its source texture.
   *
   * @param viewport Geometry at the requested zoom.
   * @return Source zoom that covers at least the requested cell dimensions.
   */
  double integer_scaled_tile_zoom(const Viewport& viewport);

  /**
   * @brief Calculate visible half-open cell intervals for pass geometry.
   *
   * The intervals are clamped to map dimensions and include partially
   * visible cells before any tile-overflow padding is applied.
   *
   * @param viewport Geometry and target extent for a render pass.
   * @return Horizontal and vertical cell intervals.
   */
  RenderRanges render_ranges(const Viewport& viewport);

  /**
   * @brief Position one cell relative to the render target.
   *
   * @param viewport Geometry including zoom and target-relative offset.
   * @param x Zero-based column index.
   * @param y Zero-based row index.
   * @return Pixel rectangle for the selected cell.
   */
  Pixils::Rect tile_rect(const Viewport& viewport, int x, int y);

  /**
   * @brief Intersect a requested clip with an optional existing clip.
   *
   * @param current Existing clip, or none when the target is unclipped.
   * @param requested Additional target rectangle to clip against.
   * @return Effective rectangle, with zero size when the clips do not meet.
   */
  Pixils::Rect intersect_clip_rect(const std::optional<Pixils::Rect>& current,
                                   const Pixils::Rect& requested);

  /**
   * @brief Divide a nonnegative value by a positive divisor, rounding up.
   *
   * Negative values are clamped to zero before division.
   *
   * @param value Pixel extent to divide.
   * @param divisor Positive cell dimension.
   * @return Required number of whole cells.
   */
  int ceil_positive_div(int value, int divisor);

  /**
   * @brief Extend visible ranges by already-calculated cell padding.
   *
   * The expanded ranges remain within map bounds. Padding discovery from
   * tile definitions belongs to layer traversal.
   *
   * @param viewport Pass geometry whose ranges are updated.
   * @param padding Extra cells needed on each side.
   */
  void pad_render_ranges(Viewport* viewport, const DrawRangePadding& padding);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__VIEWPORT_H */
