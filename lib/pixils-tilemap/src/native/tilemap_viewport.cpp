#include "tilemap_viewport.h"

#include <algorithm>
#include <cmath>

namespace Pixils::Tilemap
{
  Pixils::Rect intersect_clip_rect(const std::optional<Pixils::Rect>& current,
                                   const Pixils::Rect& requested)
  {
    if (!current) return requested;

    int x1 = std::max(current->x, requested.x);
    int y1 = std::max(current->y, requested.y);
    int x2 = std::min(current->x + current->w, requested.x + requested.w);
    int y2 = std::min(current->y + current->h, requested.y + requested.h);

    return Pixils::Rect{x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
  }

  int ceil_positive_div(int value, int divisor)
  {
    value = std::max(0, value);
    int q = value / divisor;
    return q * divisor == value ? q : q + 1;
  }

  static AxisRange render_axis_range(int size, int offset, int tile_size, int max_count)
  {
    if (size <= 0 || tile_size <= 0 || max_count <= 0) return {};

    int start = std::max(0, std::min(max_count, std::max(0, offset) / tile_size));
    int end = std::max(0, std::min(max_count, ceil_positive_div(size + offset, tile_size)));
    return AxisRange{start, std::max(start, end)};
  }

  TileDim scaled_tile_size(const Viewport& viewport)
  {
    return TileDim{
      std::max(1, static_cast<int>(std::round(viewport.tile_size.w * viewport.zoom))),
      std::max(1, static_cast<int>(std::round(viewport.tile_size.h * viewport.zoom)))};
  }

  double scaled_tile_width(const Viewport& viewport)
  {
    return static_cast<double>(viewport.tile_size.w) * viewport.zoom;
  }

  double scaled_tile_height(const Viewport& viewport)
  {
    return static_cast<double>(viewport.tile_size.h) * viewport.zoom;
  }

  static bool effectively_integer(double value)
  {
    return std::abs(value - std::round(value)) < 0.000001;
  }

  bool has_fractional_scaled_tile_size(const Viewport& viewport)
  {
    return !effectively_integer(scaled_tile_width(viewport)) ||
           !effectively_integer(scaled_tile_height(viewport));
  }

  double integer_scaled_tile_zoom(const Viewport& viewport)
  {
    double width_zoom =
      std::ceil(scaled_tile_width(viewport)) / static_cast<double>(viewport.tile_size.w);
    double height_zoom =
      std::ceil(scaled_tile_height(viewport)) / static_cast<double>(viewport.tile_size.h);
    return std::max(width_zoom, height_zoom);
  }

  RenderRanges render_ranges(const Viewport& viewport)
  {
    TileDim size = scaled_tile_size(viewport);
    Pixils::Rect rect =
      viewport.has_target_rect
        ? viewport.target_rect
        : Pixils::Rect{0, 0, viewport.map_width * size.w, viewport.map_height * size.h};
    return RenderRanges{
      render_axis_range(rect.w, viewport.offset.x, size.w, viewport.map_width),
      render_axis_range(rect.h, viewport.offset.y, size.h, viewport.map_height)};
  }

  Viewport make_viewport(int map_width,
                         int map_height,
                         TileDim tile_size,
                         double zoom,
                         const Pixils::Point& offset,
                         const std::optional<Pixils::Rect>& target_rect)
  {
    Viewport viewport;
    viewport.map_width = map_width;
    viewport.map_height = map_height;
    viewport.tile_size = tile_size;
    viewport.zoom = zoom;
    viewport.offset.x = static_cast<int>(offset.x);
    viewport.offset.y = static_cast<int>(offset.y);

    if (target_rect)
    {
      viewport.has_target_rect = true;
      viewport.target_rect = *target_rect;
      viewport.render_offset.x = viewport.offset.x - viewport.target_rect.x;
      viewport.render_offset.y = viewport.offset.y - viewport.target_rect.y;
    }
    else
    {
      viewport.render_offset = viewport.offset;
    }

    viewport.ranges = render_ranges(viewport);
    return viewport;
  }

  Pixils::Rect tile_rect(const Viewport& viewport, int x, int y)
  {
    TileDim size = scaled_tile_size(viewport);
    return Pixils::Rect{(x * size.w) - viewport.render_offset.x,
                        (y * size.h) - viewport.render_offset.y,
                        size.w,
                        size.h};
  }

  static void pad_axis_range(AxisRange* range, int before, int after, int max_count)
  {
    range->start = std::max(0, range->start - before);
    range->end = std::min(max_count, range->end + after);
  }

  void pad_render_ranges(Viewport* viewport, const DrawRangePadding& padding)
  {
    pad_axis_range(&viewport->ranges.x, padding.left, padding.right, viewport->map_width);
    pad_axis_range(&viewport->ranges.y, padding.top, padding.bottom, viewport->map_height);
  }
} // namespace Pixils::Tilemap
