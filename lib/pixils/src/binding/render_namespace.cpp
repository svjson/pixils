
#include "pixils/binding/render_namespace.h"

#include <pixils/asset/registry.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>
#include <pixils/binding/rect_namespace.h>
#include <pixils/context.h>
#include <pixils/font_registry.h>
#include <pixils/geom.h>
#include <pixils/image_render.h>
#include <pixils/image_projection.h>
#include <pixils/runtime/text_rendering.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_version.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <roo/host/schema.h>
#include <roo/namespace.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/exec_node.h>
#include <roo/runtime/lower.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#if SDL_VERSION_ATLEAST(3, 0, 0) && (defined(__unix__) || defined(__APPLE__))
#define PIXILS_HAS_DYNAMIC_SDL_RENDER_GEOMETRY 1
#include <dlfcn.h>
#endif

namespace Pixils::Script
{
  namespace MapKey
  {
    SHKEY(CLOSE, "close");
    SHKEY(COLOR, "color");
    SHKEY(COLORS, "colors");
    SHKEY(FILL, "fill");
    SHKEY(FILL_STYLE, "fill-style");
    SHKEY(CLIP_RECT, "clip-rect");
    SHKEY(LINE_JOIN, "line-join");
    SHKEY(OFFSET, "offset");
    SHKEY(POS, "pos");
    SHKEY(REPEAT_X, "repeat-x?");
    SHKEY(REPEAT_Y, "repeat-y?");
    SHKEY(RASTERIZATION, "rasterization");
    SHKEY(ROTATION, "rotation");
    SHKEY(SCALE, "scale");
    SHKEY(SAMPLING, "sampling");
    SHKEY(SOURCE, "source");
    SHKEY(STROKE_WIDTH, "stroke-width");
    SHKEY(TARGET, "target");
    SHKEY(FILL_STYLE_TYPE, "type");
    SHKEY(OPACITY, "opacity");
    SHKEY(MASK_COLOR, "mask-color");
    SHKEY(BLEND_MODE, "blend-mode");
    SHKEY(FLIP_X, "flip-x?");
    SHKEY(FLIP_Y, "flip-y?");
  } // namespace MapKey

  namespace Function
  {
    namespace
    {
      using SurfacePtr = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

      struct RenderTargetGuard
      {
        RenderContext& rc;
        SDL_Texture* previous_target;

        RenderTargetGuard(RenderContext& rc, SDL_Texture* target)
          : rc(rc)
          , previous_target(rc.current_render_target)
        {
          rc.set_render_target(target);
        }

        ~RenderTargetGuard() { rc.set_render_target(previous_target); }
      };

      std::pair<std::string, std::string> parse_resource_keyword(const Roo::sptr_val& value)
      {
        auto [bundle_id, resource_id] = value->qual();
        if (bundle_id.empty() || resource_id.empty())
        {
          throw Roo::TypeError("Image resource must be a qualified keyword");
        }
        return {bundle_id, resource_id};
      }

      Uint8 opacity_to_alpha(float opacity)
      {
        return static_cast<Uint8>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
      }

      bool dict_contains(const Roo::sptr_val& value, const std::string& key)
      {
        return value && value->type == Roo::Value::Type::MAP &&
               Roo::Dict::contains_key(*value, key);
      }

      bool image_options_map(const Roo::sptr_val& value)
      {
        if (!value || value->type != Roo::Value::Type::MAP) return false;

        return dict_contains(value, std::get<std::string>(MapKey::POS->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::TARGET->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::CLIP_RECT->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::SCALE->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::SAMPLING->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::SOURCE->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::OPACITY->value)) ||
               dict_contains(value, "mask") ||
               dict_contains(value, std::get<std::string>(MapKey::MASK_COLOR->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::BLEND_MODE->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::ROTATION->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::FLIP_X->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::FLIP_Y->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::REPEAT_X->value)) ||
               dict_contains(value, std::get<std::string>(MapKey::REPEAT_Y->value));
      }

      bool rect_like_map(const Roo::sptr_val& value)
      {
        return dict_contains(value, "w") || dict_contains(value, "h");
      }

      bool seq_value(const Roo::sptr_val& value)
      {
        return value && (value->type == Roo::Value::Type::VECTOR ||
                         value->type == Roo::Value::Type::LIST);
      }

      Color color_from_value(Roo::Context& ctx,
                             Roo::sptr_val value,
                             const std::string& context)
      {
        if (!value)
        {
          throw Roo::TypeError(context + " must be a color.");
        }

        if (!HostType::COLOR.is_type_of(*value))
        {
          auto coercion = HostType::COLOR.coerce(ctx, value);
          if (!coercion.success)
          {
            throw Roo::TypeError(context + " must be a color.");
          }
          value = coercion.result;
        }

        return Roo::obj<Color>(*value);
      }

      Uint8 interpolated_channel(float a, float b, float c, float wa, float wb, float wc)
      {
        const float value = (a * wa) + (b * wb) + (c * wc);
        return static_cast<Uint8>(std::lround(std::clamp(value, 0.0f, 255.0f)));
      }

      Color interpolated_color(const Color& a,
                               const Color& b,
                               const Color& c,
                               float wa,
                               float wb,
                               float wc)
      {
        return Color{interpolated_channel(a.r, b.r, c.r, wa, wb, wc),
                     interpolated_channel(a.g, b.g, c.g, wa, wb, wc),
                     interpolated_channel(a.b, b.b, c.b, wa, wb, wc),
                     interpolated_channel(a.a, b.a, c.a, wa, wb, wc)};
      }

      enum class Rasterization
      {
        PIXEL,
        SMOOTH
      };

      enum class LineJoin
      {
        NONE,
        MITER,
        ROUND,
        BEVEL
      };

      void fill_horizontal_span(SDL_Renderer* renderer, int x1, int x2, int y)
      {
        if (x2 < x1) std::swap(x1, x2);
        SDL_Rect rect{x1, y, x2 - x1 + 1, 1};
        render_fill_rect(renderer, &rect);
      }

      void fill_pixel(SDL_Renderer* renderer, int x, int y)
      {
        SDL_Rect rect{x, y, 1, 1};
        render_fill_rect(renderer, &rect);
      }

      void fill_pixel(SDL_Renderer* renderer, int x, int y, const Color& color)
      {
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        fill_pixel(renderer, x, y);
      }

      Color current_render_color(SDL_Renderer* renderer)
      {
        Uint8 r = 0xff;
        Uint8 g = 0xff;
        Uint8 b = 0xff;
        Uint8 a = 0xff;
        SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
        return Color{r, g, b, a};
      }

      Uint8 coverage_alpha(const Color& color, double coverage)
      {
        return static_cast<Uint8>(
          std::lround(static_cast<double>(color.a) * std::clamp(coverage, 0.0, 1.0)));
      }

      void fill_coverage_pixel(SDL_Renderer* renderer,
                               int x,
                               int y,
                               const Color& color,
                               double coverage)
      {
        const Uint8 alpha = coverage_alpha(color, coverage);
        if (alpha == 0) return;
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, alpha);
        fill_pixel(renderer, x, y);
      }

      void draw_circle_outline(SDL_Renderer* renderer, int cx, int cy, int radius)
      {
        int x = 0;
        int y = radius;
        int d = 3 - (2 * radius);

        while (y >= x)
        {
          fill_pixel(renderer, cx + x, cy + y);
          fill_pixel(renderer, cx - x, cy + y);
          fill_pixel(renderer, cx + x, cy - y);
          fill_pixel(renderer, cx - x, cy - y);
          fill_pixel(renderer, cx + y, cy + x);
          fill_pixel(renderer, cx - y, cy + x);
          fill_pixel(renderer, cx + y, cy - x);
          fill_pixel(renderer, cx - y, cy - x);

          x++;
          if (d > 0)
          {
            y--;
            d = d + (4 * (x - y)) + 10;
          }
          else
          {
            d = d + (4 * x) + 6;
          }
        }
      }

      void draw_smooth_circle_outline(SDL_Renderer* renderer,
                                      int cx,
                                      int cy,
                                      int radius,
                                      const Color& color)
      {
        if (radius == 0)
        {
          fill_coverage_pixel(renderer, cx, cy, color, 1.0);
          return;
        }

        const int bounds = radius + 1;
        for (int y = -bounds; y <= bounds; y++)
        {
          for (int x = -bounds; x <= bounds; x++)
          {
            const double distance = std::sqrt(static_cast<double>((x * x) + (y * y)));
            const double coverage = 1.0 - std::abs(distance - static_cast<double>(radius));
            fill_coverage_pixel(renderer, cx + x, cy + y, color, coverage);
          }
        }
      }

      void draw_filled_circle(SDL_Renderer* renderer, int cx, int cy, int radius)
      {
        const int radius_squared = radius * radius;
        for (int y = -radius; y <= radius; y++)
        {
          const int x = static_cast<int>(
            std::floor(std::sqrt(static_cast<double>(radius_squared - (y * y)))));
          fill_horizontal_span(renderer, cx - x, cx + x, cy + y);
        }
      }

      void draw_smooth_filled_circle(SDL_Renderer* renderer,
                                     int cx,
                                     int cy,
                                     int radius,
                                     const Color& color)
      {
        const int bounds = radius + 1;
        for (int y = -bounds; y <= bounds; y++)
        {
          for (int x = -bounds; x <= bounds; x++)
          {
            const double distance = std::sqrt(static_cast<double>((x * x) + (y * y)));
            const double coverage = static_cast<double>(radius) + 0.5 - distance;
            fill_coverage_pixel(renderer, cx + x, cy + y, color, coverage);
          }
        }
      }

      int ellipse_x_for_y(int rx, int ry, int y)
      {
        if (ry == 0) return rx;
        const double normalized_y = static_cast<double>(y) / static_cast<double>(ry);
        const double remaining = std::max(0.0, 1.0 - (normalized_y * normalized_y));
        return static_cast<int>(std::floor(static_cast<double>(rx) * std::sqrt(remaining)));
      }

      int ellipse_y_for_x(int rx, int ry, int x)
      {
        if (rx == 0) return ry;
        const double normalized_x = static_cast<double>(x) / static_cast<double>(rx);
        const double remaining = std::max(0.0, 1.0 - (normalized_x * normalized_x));
        return static_cast<int>(std::floor(static_cast<double>(ry) * std::sqrt(remaining)));
      }

      void draw_filled_ellipse(SDL_Renderer* renderer, int cx, int cy, int rx, int ry)
      {
        if (ry == 0)
        {
          fill_horizontal_span(renderer, cx - rx, cx + rx, cy);
          return;
        }

        for (int y = -ry; y <= ry; y++)
        {
          const int x = ellipse_x_for_y(rx, ry, y);
          fill_horizontal_span(renderer, cx - x, cx + x, cy + y);
        }
      }

      double ellipse_edge_distance(int x, int y, int rx, int ry)
      {
        const double nx = static_cast<double>(x) / static_cast<double>(rx);
        const double ny = static_cast<double>(y) / static_cast<double>(ry);
        const double normalized_distance = std::sqrt((nx * nx) + (ny * ny));
        return (normalized_distance - 1.0) * static_cast<double>(std::min(rx, ry));
      }

      void draw_smooth_filled_ellipse(SDL_Renderer* renderer,
                                      int cx,
                                      int cy,
                                      int rx,
                                      int ry,
                                      const Color& color)
      {
        if (rx == 0 || ry == 0)
        {
          draw_filled_ellipse(renderer, cx, cy, rx, ry);
          return;
        }

        for (int y = -ry - 1; y <= ry + 1; y++)
        {
          for (int x = -rx - 1; x <= rx + 1; x++)
          {
            const double coverage = 0.5 - ellipse_edge_distance(x, y, rx, ry);
            fill_coverage_pixel(renderer, cx + x, cy + y, color, coverage);
          }
        }
      }

      void draw_ellipse_outline(SDL_Renderer* renderer, int cx, int cy, int rx, int ry)
      {
        if (rx == 0 && ry == 0)
        {
          fill_pixel(renderer, cx, cy);
          return;
        }
        if (ry == 0)
        {
          fill_horizontal_span(renderer, cx - rx, cx + rx, cy);
          return;
        }
        if (rx == 0)
        {
          for (int y = -ry; y <= ry; y++)
          {
            fill_pixel(renderer, cx, cy + y);
          }
          return;
        }

        for (int y = -ry; y <= ry; y++)
        {
          const int x = ellipse_x_for_y(rx, ry, y);
          fill_pixel(renderer, cx + x, cy + y);
          fill_pixel(renderer, cx - x, cy + y);
        }

        for (int x = -rx; x <= rx; x++)
        {
          const int y = ellipse_y_for_x(rx, ry, x);
          fill_pixel(renderer, cx + x, cy + y);
          fill_pixel(renderer, cx + x, cy - y);
        }
      }

      void draw_smooth_ellipse_outline(SDL_Renderer* renderer,
                                       int cx,
                                       int cy,
                                       int rx,
                                       int ry,
                                       const Color& color)
      {
        if (rx == 0 || ry == 0)
        {
          draw_ellipse_outline(renderer, cx, cy, rx, ry);
          return;
        }

        for (int y = -ry - 1; y <= ry + 1; y++)
        {
          for (int x = -rx - 1; x <= rx + 1; x++)
          {
            const double coverage = 1.0 - std::abs(ellipse_edge_distance(x, y, rx, ry));
            fill_coverage_pixel(renderer, cx + x, cy + y, color, coverage);
          }
        }
      }

      template <typename Points>
      void draw_filled_polygon(SDL_Renderer* renderer,
                               const Points& points,
                               std::vector<float>& intersections)
      {
        if (points.size() < 3) return;

        float min_y = points.front().y;
        float max_y = points.front().y;
        for (const Point& point : points)
        {
          min_y = std::min(min_y, point.y);
          max_y = std::max(max_y, point.y);
        }

        const int first_y = static_cast<int>(std::floor(min_y));
        const int last_y = static_cast<int>(std::ceil(max_y)) - 1;
        intersections.reserve(points.size());

        for (int y = first_y; y <= last_y; y++)
        {
          const float scan_y = static_cast<float>(y) + 0.5f;
          intersections.clear();

          for (size_t i = 0; i < points.size(); i++)
          {
            const Point& a = points[i];
            const Point& b = points[(i + 1) % points.size()];
            const float edge_min_y = std::min(a.y, b.y);
            const float edge_max_y = std::max(a.y, b.y);

            if (edge_min_y == edge_max_y || scan_y < edge_min_y || scan_y >= edge_max_y)
            {
              continue;
            }

            const float t = (scan_y - a.y) / (b.y - a.y);
            intersections.push_back(a.x + (t * (b.x - a.x)));
          }

          std::sort(intersections.begin(), intersections.end());
          for (size_t i = 0; i + 1 < intersections.size(); i += 2)
          {
            const int x1 = static_cast<int>(std::ceil(intersections[i] - 0.5f));
            const int x2 = static_cast<int>(
              std::floor(std::nextafter(intersections[i + 1] - 0.5f,
                                        -std::numeric_limits<float>::infinity())));
            if (x2 >= x1)
            {
              fill_horizontal_span(renderer, x1, x2, y);
            }
          }
        }
      }

      struct VertexColoredPoint
      {
        Point point;
        Color color;
      };

      SDL_FColor sdl_color(const Color& color)
      {
        return SDL_FColor{static_cast<float>(color.r) / 255.0f,
                          static_cast<float>(color.g) / 255.0f,
                          static_cast<float>(color.b) / 255.0f,
                          static_cast<float>(color.a) / 255.0f};
      }

      SDL_FPoint sdl_point(const Point& point)
      {
        return SDL_FPoint{point.x, point.y};
      }

#if defined(PIXILS_HAS_DYNAMIC_SDL_RENDER_GEOMETRY)
      using SDLRenderGeometryFn =
        bool (*)(SDL_Renderer*, SDL_Texture*, const SDL_Vertex*, int, const int*, int);
#if SDL_VERSION_ATLEAST(3, 2, 0)
      using SDLRenderGeometryRawFn = bool (*)(SDL_Renderer*,
                                              SDL_Texture*,
                                              const float*,
                                              int,
                                              const SDL_FColor*,
                                              int,
                                              const float*,
                                              int,
                                              int,
                                              const void*,
                                              int,
                                              int);
#else
      using SDLRenderGeometryRawFn = std::nullptr_t;
#endif

      SDLRenderGeometryFn sdl_render_geometry_fn()
      {
        static SDLRenderGeometryFn fn =
          reinterpret_cast<SDLRenderGeometryFn>(dlsym(RTLD_DEFAULT, "SDL_RenderGeometry"));
        return fn;
      }

      SDLRenderGeometryRawFn sdl_render_geometry_raw_fn()
      {
#if SDL_VERSION_ATLEAST(3, 2, 0)
        static SDLRenderGeometryRawFn fn = SDL_RenderGeometryRaw;
        return fn;
#else
        return nullptr;
#endif
      }
#else
      using SDLRenderGeometryFn = std::nullptr_t;
      using SDLRenderGeometryRawFn = std::nullptr_t;

      SDLRenderGeometryFn sdl_render_geometry_fn()
      {
        return nullptr;
      }

      SDLRenderGeometryRawFn sdl_render_geometry_raw_fn()
      {
        return nullptr;
      }
#endif

      struct BarycentricWeights
      {
        float a = 0.0f;
        float b = 0.0f;
        float c = 0.0f;
      };

      std::optional<BarycentricWeights> barycentric_weights(const Point& p,
                                                            const Point& a,
                                                            const Point& b,
                                                            const Point& c)
      {
        const float denominator = ((b.y - c.y) * (a.x - c.x)) + ((c.x - b.x) * (a.y - c.y));
        if (std::abs(denominator) <= std::numeric_limits<float>::epsilon())
        {
          return std::nullopt;
        }

        BarycentricWeights weights;
        weights.a =
          (((b.y - c.y) * (p.x - c.x)) + ((c.x - b.x) * (p.y - c.y))) / denominator;
        weights.b =
          (((c.y - a.y) * (p.x - c.x)) + ((a.x - c.x) * (p.y - c.y))) / denominator;
        weights.c = 1.0f - weights.a - weights.b;

        constexpr float EPSILON = -0.00001f;
        if (weights.a < EPSILON || weights.b < EPSILON || weights.c < EPSILON)
        {
          return std::nullopt;
        }

        return weights;
      }

      struct BarycentricCoefficients
      {
        float a_dx = 0.0f;
        float a_dy = 0.0f;
        float a_base = 0.0f;
        float b_dx = 0.0f;
        float b_dy = 0.0f;
        float b_base = 0.0f;

        BarycentricWeights weights_at(float x, float y) const
        {
          const float a = (a_dx * x) + (a_dy * y) + a_base;
          const float b = (b_dx * x) + (b_dy * y) + b_base;
          return BarycentricWeights{a, b, 1.0f - a - b};
        }
      };

      std::optional<BarycentricCoefficients> barycentric_coefficients(const Point& a,
                                                                      const Point& b,
                                                                      const Point& c)
      {
        const float denominator = ((b.y - c.y) * (a.x - c.x)) + ((c.x - b.x) * (a.y - c.y));
        if (std::abs(denominator) <= std::numeric_limits<float>::epsilon())
        {
          return std::nullopt;
        }

        BarycentricCoefficients coeffs;
        coeffs.a_dx = (b.y - c.y) / denominator;
        coeffs.a_dy = (c.x - b.x) / denominator;
        coeffs.a_base = -((coeffs.a_dx * c.x) + (coeffs.a_dy * c.y));
        coeffs.b_dx = (c.y - a.y) / denominator;
        coeffs.b_dy = (a.x - c.x) / denominator;
        coeffs.b_base = -((coeffs.b_dx * c.x) + (coeffs.b_dy * c.y));
        return coeffs;
      }

      bool barycentric_inside(const BarycentricWeights& weights)
      {
        constexpr float EPSILON = -0.00001f;
        return weights.a >= EPSILON && weights.b >= EPSILON && weights.c >= EPSILON;
      }

      bool constrain_barycentric_x_range(float dx,
                                         float row_base,
                                         float& min_center_x,
                                         float& max_center_x)
      {
        constexpr float WEIGHT_EPSILON = -0.00001f;
        constexpr float SLOPE_EPSILON = 0.000000001f;

        if (std::abs(dx) <= SLOPE_EPSILON)
        {
          return row_base >= WEIGHT_EPSILON;
        }

        const float bound = (WEIGHT_EPSILON - row_base) / dx;
        if (dx > 0.0f)
        {
          min_center_x = std::max(min_center_x, bound);
        }
        else
        {
          max_center_x = std::min(max_center_x, bound);
        }

        return min_center_x <= max_center_x;
      }

      size_t coverage_index(int x, int y, int origin_x, int origin_y, int width)
      {
        return (static_cast<size_t>(y - origin_y) * static_cast<size_t>(width)) +
               static_cast<size_t>(x - origin_x);
      }

      void draw_vertex_colored_triangle(SDL_Renderer* renderer,
                                        const VertexColoredPoint& a,
                                        const VertexColoredPoint& b,
                                        const VertexColoredPoint& c,
                                        int coverage_origin_x,
                                        int coverage_origin_y,
                                        int coverage_width,
                                        std::vector<unsigned char>* coverage)
      {
        auto coeffs = barycentric_coefficients(a.point, b.point, c.point);
        if (!coeffs) return;

        const float min_x = std::min({a.point.x, b.point.x, c.point.x});
        const float max_x = std::max({a.point.x, b.point.x, c.point.x});
        const float min_y = std::min({a.point.y, b.point.y, c.point.y});
        const float max_y = std::max({a.point.y, b.point.y, c.point.y});

        const int first_x = static_cast<int>(std::floor(min_x));
        const int last_x = static_cast<int>(std::ceil(max_x)) - 1;
        const int first_y = static_cast<int>(std::floor(min_y));
        const int last_y = static_cast<int>(std::ceil(max_y)) - 1;

        for (int y = first_y; y <= last_y; y++)
        {
          const float pixel_y = static_cast<float>(y) + 0.5f;
          float min_center_x = static_cast<float>(first_x) + 0.5f;
          float max_center_x = static_cast<float>(last_x) + 0.5f;
          const float a_row_base = (coeffs->a_dy * pixel_y) + coeffs->a_base;
          const float b_row_base = (coeffs->b_dy * pixel_y) + coeffs->b_base;
          const float c_row_base = 1.0f - a_row_base - b_row_base;
          const float c_dx = -coeffs->a_dx - coeffs->b_dx;

          if (!constrain_barycentric_x_range(coeffs->a_dx,
                                             a_row_base,
                                             min_center_x,
                                             max_center_x) ||
              !constrain_barycentric_x_range(coeffs->b_dx,
                                             b_row_base,
                                             min_center_x,
                                             max_center_x) ||
              !constrain_barycentric_x_range(c_dx, c_row_base, min_center_x, max_center_x))
          {
            continue;
          }

          const int row_first_x =
            std::max(first_x, static_cast<int>(std::ceil(min_center_x - 0.5f)));
          const int row_last_x =
            std::min(last_x, static_cast<int>(std::floor(max_center_x - 0.5f)));
          if (row_last_x < row_first_x) continue;

          BarycentricWeights weights =
            coeffs->weights_at(static_cast<float>(row_first_x) + 0.5f, pixel_y);

          for (int x = row_first_x; x <= row_last_x; x++)
          {
            if (barycentric_inside(weights))
            {
              bool already_drawn = false;
              if (coverage)
              {
                const size_t index =
                  coverage_index(x, y, coverage_origin_x, coverage_origin_y, coverage_width);
                already_drawn = (*coverage)[index] != 0;
                (*coverage)[index] = 1;
              }

              if (!already_drawn)
              {
                fill_pixel(renderer,
                           x,
                           y,
                           interpolated_color(a.color,
                                              b.color,
                                              c.color,
                                              weights.a,
                                              weights.b,
                                              weights.c));
              }
            }

            weights.a += coeffs->a_dx;
            weights.b += coeffs->b_dx;
            weights.c -= coeffs->a_dx + coeffs->b_dx;
          }
        }
      }

      float cross_product(const Point& a, const Point& b, const Point& c)
      {
        return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
      }

      float signed_polygon_area(const std::vector<Point>& points)
      {
        float area = 0.0f;
        for (size_t i = 0; i < points.size(); i++)
        {
          const Point& a = points[i];
          const Point& b = points[(i + 1) % points.size()];
          area += (a.x * b.y) - (b.x * a.y);
        }
        return area * 0.5f;
      }

      bool point_in_triangle(const Point& p, const Point& a, const Point& b, const Point& c)
      {
        return barycentric_weights(p, a, b, c).has_value();
      }

      std::vector<std::array<size_t, 3>> triangulate_polygon(
        const std::vector<Point>& points)
      {
        std::vector<std::array<size_t, 3>> triangles;
        if (points.size() < 3) return triangles;

        const float area = signed_polygon_area(points);
        if (std::abs(area) <= std::numeric_limits<float>::epsilon()) return triangles;

        const bool ccw = area > 0.0f;
        std::vector<size_t> remaining;
        remaining.reserve(points.size());
        for (size_t i = 0; i < points.size(); i++)
        {
          remaining.push_back(i);
        }

        size_t guard = 0;
        while (remaining.size() > 3 && guard < points.size() * points.size())
        {
          bool clipped = false;
          for (size_t i = 0; i < remaining.size(); i++)
          {
            const size_t prev_index =
              remaining[(i + remaining.size() - 1) % remaining.size()];
            const size_t curr_index = remaining[i];
            const size_t next_index = remaining[(i + 1) % remaining.size()];

            const Point& prev = points[prev_index];
            const Point& curr = points[curr_index];
            const Point& next = points[next_index];
            const float cross = cross_product(prev, curr, next);
            if ((ccw && cross <= 0.00001f) || (!ccw && cross >= -0.00001f))
            {
              continue;
            }

            bool contains_point = false;
            for (size_t test_index : remaining)
            {
              if (test_index == prev_index || test_index == curr_index ||
                  test_index == next_index)
              {
                continue;
              }

              if (point_in_triangle(points[test_index], prev, curr, next))
              {
                contains_point = true;
                break;
              }
            }

            if (contains_point) continue;

            triangles.push_back({prev_index, curr_index, next_index});
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
          }

          if (!clipped) break;
          guard++;
        }

        if (remaining.size() == 3)
        {
          triangles.push_back({remaining[0], remaining[1], remaining[2]});
        }

        return triangles;
      }

      bool draw_vertex_colored_polygon_geometry(
        RenderContext& rc,
        const std::vector<VertexColoredPoint>& vertices,
        const std::vector<std::array<size_t, 3>>& triangles)
      {
#if defined(PIXILS_HAS_DYNAMIC_SDL_RENDER_GEOMETRY)
        if (!rc.enable_render_geometry) return false;

        SDLRenderGeometryFn render_geometry = sdl_render_geometry_fn();
        if (!render_geometry) return false;

        std::vector<SDL_Vertex> sdl_vertices;
        sdl_vertices.reserve(triangles.size() * 3);

        for (const auto& triangle : triangles)
        {
          for (size_t vertex_index : triangle)
          {
            const VertexColoredPoint& vertex = vertices[vertex_index];
            sdl_vertices.push_back(SDL_Vertex{
              sdl_point(vertex.point),
              sdl_color(vertex.color),
              SDL_FPoint{0.0f, 0.0f},
            });
          }
        }

        if (sdl_vertices.empty()) return true;

        return render_geometry(rc.renderer,
                               nullptr,
                               sdl_vertices.data(),
                               static_cast<int>(sdl_vertices.size()),
                               nullptr,
                               0);
#else
        (void)rc;
        (void)vertices;
        (void)triangles;
        return false;
#endif
      }

      void draw_filled_vertex_colored_polygon(RenderContext& rc,
                                              const std::vector<Point>& points,
                                              const std::vector<Color>& colors)
      {
        if (points.size() != colors.size() || points.size() < 3) return;

        std::vector<std::array<size_t, 3>> triangles = triangulate_polygon(points);
        if (triangles.empty()) return;
        if (triangles.size() != points.size() - 2)
        {
          throw Roo::TypeError(
            "polygon!: could not triangulate :fill-style :vertex-colors polygon.");
        }

        std::vector<VertexColoredPoint> vertices;
        vertices.reserve(points.size());
        for (size_t i = 0; i < points.size(); i++)
        {
          vertices.push_back(VertexColoredPoint{points[i], colors[i]});
        }

        if (draw_vertex_colored_polygon_geometry(rc, vertices, triangles))
        {
          return;
        }

        float min_x = points.front().x;
        float max_x = points.front().x;
        float min_y = points.front().y;
        float max_y = points.front().y;
        for (const Point& point : points)
        {
          min_x = std::min(min_x, point.x);
          max_x = std::max(max_x, point.x);
          min_y = std::min(min_y, point.y);
          max_y = std::max(max_y, point.y);
        }

        const int first_x = static_cast<int>(std::floor(min_x));
        const int last_x = static_cast<int>(std::ceil(max_x)) - 1;
        const int first_y = static_cast<int>(std::floor(min_y));
        const int last_y = static_cast<int>(std::ceil(max_y)) - 1;

        const int coverage_width = std::max(0, last_x - first_x + 1);
        const int coverage_height = std::max(0, last_y - first_y + 1);
        std::vector<unsigned char> coverage;
        if (triangles.size() > 1 && coverage_width > 0 && coverage_height > 0)
        {
          coverage.resize(static_cast<size_t>(coverage_width) *
                          static_cast<size_t>(coverage_height));
        }

        for (const auto& triangle : triangles)
        {
          draw_vertex_colored_triangle(rc.renderer,
                                       vertices[triangle[0]],
                                       vertices[triangle[1]],
                                       vertices[triangle[2]],
                                       first_x,
                                       first_y,
                                       coverage_width,
                                       coverage.empty() ? nullptr : &coverage);
        }
      }

      void draw_filled_quad(SDL_Renderer* renderer, const std::array<Point, 4>& points)
      {
        float min_y = points.front().y;
        float max_y = points.front().y;
        for (const Point& point : points)
        {
          min_y = std::min(min_y, point.y);
          max_y = std::max(max_y, point.y);
        }

        const int first_y = static_cast<int>(std::floor(min_y));
        const int last_y = static_cast<int>(std::ceil(max_y)) - 1;
        std::array<float, 4> intersections{};

        for (int y = first_y; y <= last_y; y++)
        {
          const float scan_y = static_cast<float>(y) + 0.5f;
          size_t intersection_count = 0;

          for (size_t i = 0; i < points.size(); i++)
          {
            const Point& a = points[i];
            const Point& b = points[(i + 1) % points.size()];
            const float edge_min_y = std::min(a.y, b.y);
            const float edge_max_y = std::max(a.y, b.y);

            if (edge_min_y == edge_max_y || scan_y < edge_min_y || scan_y >= edge_max_y)
            {
              continue;
            }

            const float t = (scan_y - a.y) / (b.y - a.y);
            intersections[intersection_count++] = a.x + (t * (b.x - a.x));
          }

          for (size_t i = 1; i < intersection_count; i++)
          {
            float value = intersections[i];
            size_t j = i;
            while (j > 0 && intersections[j - 1] > value)
            {
              intersections[j] = intersections[j - 1];
              j--;
            }
            intersections[j] = value;
          }

          for (size_t i = 0; i + 1 < intersection_count; i += 2)
          {
            const int x1 = static_cast<int>(std::ceil(intersections[i] - 0.5f));
            const int x2 = static_cast<int>(
              std::floor(std::nextafter(intersections[i + 1] - 0.5f,
                                        -std::numeric_limits<float>::infinity())));
            if (x2 >= x1)
            {
              fill_horizontal_span(renderer, x1, x2, y);
            }
          }
        }
      }

      std::array<Point, 4> stroked_segment_quad(const Point& from,
                                                const Point& to,
                                                float stroke_width)
      {
        const float half_width = stroke_width * 0.5f;
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length = std::sqrt((dx * dx) + (dy * dy));
        const Point from_center{from.x + 0.5f, from.y + 0.5f};
        const Point to_center{to.x + 0.5f, to.y + 0.5f};

        if (length <= std::numeric_limits<float>::epsilon())
        {
          return {Point{from_center.x - half_width, from_center.y - half_width},
                  Point{from_center.x + half_width, from_center.y - half_width},
                  Point{from_center.x + half_width, from_center.y + half_width},
                  Point{from_center.x - half_width, from_center.y + half_width}};
        }

        const float ux = dx / length;
        const float uy = dy / length;
        const float nx = -uy * half_width;
        const float ny = ux * half_width;
        const Point start{from_center.x - (ux * 0.5f), from_center.y - (uy * 0.5f)};
        const Point end{to_center.x + (ux * 0.5f), to_center.y + (uy * 0.5f)};

        return {Point{start.x + nx, start.y + ny},
                Point{end.x + nx, end.y + ny},
                Point{end.x - nx, end.y - ny},
                Point{start.x - nx, start.y - ny}};
      }

      float point_distance(const Point& a, const Point& b)
      {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        return std::sqrt((dx * dx) + (dy * dy));
      }

      std::optional<Point> normalized_direction(const Point& from, const Point& to)
      {
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length = std::sqrt((dx * dx) + (dy * dy));
        if (length <= std::numeric_limits<float>::epsilon())
        {
          return std::nullopt;
        }
        return Point{dx / length, dy / length};
      }

      Point left_normal(const Point& direction)
      {
        return Point{-direction.y, direction.x};
      }

      Point right_normal(const Point& direction)
      {
        return Point{direction.y, -direction.x};
      }

      float direction_cross(const Point& a, const Point& b)
      {
        return (a.x * b.y) - (a.y * b.x);
      }

      std::optional<Point> line_intersection(const Point& a,
                                             const Point& direction_a,
                                             const Point& b,
                                             const Point& direction_b)
      {
        const float denominator = direction_cross(direction_a, direction_b);
        if (std::abs(denominator) <= 0.000001f)
        {
          return std::nullopt;
        }

        const Point delta = b - a;
        const float t = direction_cross(delta, direction_b) / denominator;
        return a + (direction_a * t);
      }

      void draw_bevel_join(SDL_Renderer* renderer,
                           const Point& center,
                           const Point& outer_in,
                           const Point& outer_out)
      {
        std::array<Point, 3> triangle{outer_in, outer_out, center};
        std::vector<float> intersections;
        draw_filled_polygon(renderer, triangle, intersections);
      }

      void draw_miter_join(SDL_Renderer* renderer,
                           const Point& center,
                           const Point& direction_in,
                           const Point& direction_out,
                           const Point& outer_normal_in,
                           const Point& outer_normal_out,
                           float half_width,
                           float miter_limit)
      {
        const Point outer_in = center + outer_normal_in;
        const Point outer_out = center + outer_normal_out;
        std::optional<Point> miter =
          line_intersection(outer_in, direction_in, outer_out, direction_out);

        if (!miter || point_distance(center, *miter) > half_width * miter_limit)
        {
          draw_bevel_join(renderer, center, outer_in, outer_out);
          return;
        }

        const Point miter_direction =
          (*miter - center) * (1.0f / std::max(point_distance(center, *miter), 0.000001f));
        const Point rasterized_miter = *miter + (miter_direction * 0.01f);
        std::array<Point, 4> triangle{center, outer_in, rasterized_miter, outer_out};
        std::vector<float> intersections;
        draw_filled_polygon(renderer, triangle, intersections);
      }

      void draw_round_join(SDL_Renderer* renderer,
                           const Point& center,
                           const Point& outer_normal_in,
                           const Point& outer_normal_out,
                           float half_width,
                           bool counter_clockwise)
      {
        const float start_angle = std::atan2(outer_normal_in.y, outer_normal_in.x);
        float end_angle = std::atan2(outer_normal_out.y, outer_normal_out.x);

        constexpr float TWO_PI = 6.28318530717958647692f;
        if (counter_clockwise)
        {
          while (end_angle < start_angle)
          {
            end_angle += TWO_PI;
          }
        }
        else
        {
          while (end_angle > start_angle)
          {
            end_angle -= TWO_PI;
          }
        }

        const float sweep = end_angle - start_angle;
        const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) / 0.25f)));
        std::vector<float> intersections;
        for (int i = 0; i < steps; i++)
        {
          const float a0 = start_angle + (sweep * (static_cast<float>(i) / steps));
          const float a1 = start_angle + (sweep * (static_cast<float>(i + 1) / steps));
          std::array<Point, 3> triangle{center,
                                        Point{center.x + (std::cos(a0) * half_width),
                                              center.y + (std::sin(a0) * half_width)},
                                        Point{center.x + (std::cos(a1) * half_width),
                                              center.y + (std::sin(a1) * half_width)}};
          draw_filled_polygon(renderer, triangle, intersections);
        }
      }

      void draw_stroke_join(SDL_Renderer* renderer,
                            const Point& prev,
                            const Point& curr,
                            const Point& next,
                            float stroke_width,
                            LineJoin line_join)
      {
        if (stroke_width <= 1.0f || line_join == LineJoin::NONE) return;

        std::optional<Point> in_direction = normalized_direction(prev, curr);
        std::optional<Point> out_direction = normalized_direction(curr, next);
        if (!in_direction || !out_direction) return;

        const float turn = direction_cross(*in_direction, *out_direction);
        if (std::abs(turn) <= 0.000001f) return;

        const float half_width = stroke_width * 0.5f;
        const Point center{curr.x + 0.5f, curr.y + 0.5f};
        const bool counter_clockwise = turn > 0.0f;
        const Point outer_normal_in =
          (counter_clockwise ? right_normal(*in_direction) : left_normal(*in_direction)) *
          half_width;
        const Point outer_normal_out =
          (counter_clockwise ? right_normal(*out_direction) : left_normal(*out_direction)) *
          half_width;

        if (line_join == LineJoin::ROUND)
        {
          draw_round_join(renderer,
                          center,
                          outer_normal_in,
                          outer_normal_out,
                          half_width,
                          counter_clockwise);
          return;
        }

        if (line_join == LineJoin::BEVEL)
        {
          draw_bevel_join(renderer,
                          center,
                          center + outer_normal_in,
                          center + outer_normal_out);
          return;
        }

        constexpr float DEFAULT_MITER_LIMIT = 4.0f;
        draw_miter_join(renderer,
                        center,
                        *in_direction,
                        *out_direction,
                        outer_normal_in,
                        outer_normal_out,
                        half_width,
                        DEFAULT_MITER_LIMIT);
      }

      void draw_stroked_segment(SDL_Renderer* renderer,
                                const Point& from,
                                const Point& to,
                                float stroke_width)
      {
        if (stroke_width <= 0.0f) return;

        if (stroke_width <= 1.0f)
        {
          SDL_RenderLine(renderer,
                         from.round_x(),
                         from.round_y(),
                         to.round_x(),
                         to.round_y());
          return;
        }

        const auto quad = stroked_segment_quad(from, to, stroke_width);
        draw_filled_quad(renderer, quad);
      }

      void draw_stroked_polyline(SDL_Renderer* renderer,
                                 const std::vector<Point>& points,
                                 bool close_shape,
                                 float stroke_width,
                                 LineJoin line_join)
      {
        if (stroke_width <= 0.0f || points.size() < 2) return;

        for (size_t i = 0; i + 1 < points.size(); i++)
        {
          draw_stroked_segment(renderer, points[i], points[i + 1], stroke_width);
        }

        if (close_shape)
        {
          draw_stroked_segment(renderer, points.back(), points.front(), stroke_width);
        }

        if (line_join == LineJoin::NONE || points.size() < 3) return;

        const size_t first_join = close_shape ? 0 : 1;
        const size_t last_join = close_shape ? points.size() : points.size() - 1;
        for (size_t i = first_join; i < last_join; i++)
        {
          const size_t prev_index = (i + points.size() - 1) % points.size();
          const size_t curr_index = i % points.size();
          const size_t next_index = (i + 1) % points.size();
          draw_stroke_join(renderer,
                           points[prev_index],
                           points[curr_index],
                           points[next_index],
                           stroke_width,
                           line_join);
        }
      }

      float distance_sq_to_extended_segment(const Point& sample,
                                            const Point& from,
                                            const Point& to)
      {
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length_sq = (dx * dx) + (dy * dy);
        if (length_sq <= std::numeric_limits<float>::epsilon())
        {
          const float sx = sample.x - from.x;
          const float sy = sample.y - from.y;
          return (sx * sx) + (sy * sy);
        }

        const float length = std::sqrt(length_sq);
        const float t =
          (((sample.x - from.x) * dx) + ((sample.y - from.y) * dy)) / length_sq;
        const float extension = 0.5f / length;
        const float clamped_t = std::clamp(t, -extension, 1.0f + extension);
        const float closest_x = from.x + (clamped_t * dx);
        const float closest_y = from.y + (clamped_t * dy);
        const float sx = sample.x - closest_x;
        const float sy = sample.y - closest_y;
        return (sx * sx) + (sy * sy);
      }

      bool stroke_segment_contains_sample(const Point& from,
                                          const Point& to,
                                          float stroke_width,
                                          const Point& sample)
      {
        const float half_width = stroke_width * 0.5f;
        const float threshold_sq = half_width * half_width;
        return distance_sq_to_extended_segment(sample, from, to) <= threshold_sq;
      }

      uint64_t pixel_key(int x, int y)
      {
        return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) |
               static_cast<uint32_t>(y);
      }

      int pixel_key_x(uint64_t key)
      {
        return static_cast<int32_t>(static_cast<uint32_t>(key >> 32));
      }

      int pixel_key_y(uint64_t key)
      {
        return static_cast<int32_t>(static_cast<uint32_t>(key));
      }

      int coverage_sample_count(uint16_t mask)
      {
        int count = 0;
        while (mask != 0)
        {
          count += mask & 1u;
          mask >>= 1u;
        }
        return count;
      }

      void accumulate_smooth_stroked_segment(
        std::unordered_map<uint64_t, uint16_t>& pixel_samples,
        const Point& from,
        const Point& to,
        float stroke_width)
      {
        constexpr int SAMPLE_GRID = 4;
        const float padding = (stroke_width * 0.5f) + 1.0f;
        const int first_x = static_cast<int>(std::floor(std::min(from.x, to.x) - padding));
        const int last_x = static_cast<int>(std::ceil(std::max(from.x, to.x) + padding)) - 1;
        const int first_y = static_cast<int>(std::floor(std::min(from.y, to.y) - padding));
        const int last_y = static_cast<int>(std::ceil(std::max(from.y, to.y) + padding)) - 1;

        for (int y = first_y; y <= last_y; y++)
        {
          for (int x = first_x; x <= last_x; x++)
          {
            uint16_t mask = 0;
            for (int sy = 0; sy < SAMPLE_GRID; sy++)
            {
              for (int sx = 0; sx < SAMPLE_GRID; sx++)
              {
                const Point sample{
                  static_cast<float>(x) + ((static_cast<float>(sx) + 0.5f) / SAMPLE_GRID),
                  static_cast<float>(y) + ((static_cast<float>(sy) + 0.5f) / SAMPLE_GRID)};
                if (stroke_segment_contains_sample(from, to, stroke_width, sample))
                {
                  mask |= static_cast<uint16_t>(1u << ((sy * SAMPLE_GRID) + sx));
                }
              }
            }

            if (mask != 0)
            {
              pixel_samples[pixel_key(x, y)] |= mask;
            }
          }
        }
      }

      void draw_smooth_stroked_polyline(SDL_Renderer* renderer,
                                        const std::vector<Point>& points,
                                        bool close_shape,
                                        float stroke_width,
                                        const Color& color)
      {
        if (stroke_width <= 0.0f || points.size() < 2) return;

        std::unordered_map<uint64_t, uint16_t> pixel_samples;
        float estimated_length = 0.0f;
        for (size_t i = 0; i + 1 < points.size(); i++)
        {
          estimated_length += point_distance(points[i], points[i + 1]);
        }
        if (close_shape)
        {
          estimated_length += point_distance(points.back(), points.front());
        }
        pixel_samples.reserve(
          static_cast<size_t>(std::ceil(estimated_length * (stroke_width + 2.0f) * 2.0f)));

        for (size_t i = 0; i + 1 < points.size(); i++)
        {
          accumulate_smooth_stroked_segment(pixel_samples,
                                            points[i],
                                            points[i + 1],
                                            stroke_width);
        }

        if (close_shape)
        {
          accumulate_smooth_stroked_segment(pixel_samples,
                                            points.back(),
                                            points.front(),
                                            stroke_width);
        }

        constexpr int SAMPLE_COUNT = 16;
        for (const auto& [key, mask] : pixel_samples)
        {
          fill_coverage_pixel(
            renderer,
            pixel_key_x(key),
            pixel_key_y(key),
            color,
            static_cast<double>(coverage_sample_count(mask)) / SAMPLE_COUNT);
        }
      }

      struct PolygonFillStyle
      {
        enum class Type
        {
          SOLID,
          VERTEX_COLORS
        };

        Type type = Type::SOLID;
        std::optional<Color> color = std::nullopt;
        std::vector<Color> colors;
      };

      struct SolidFillStyle
      {
        std::optional<Color> color = std::nullopt;
      };

      std::string required_keyword_property(const Roo::sptr_val& map,
                                            const std::string& key,
                                            const std::string& context)
      {
        Roo::sptr_val value = Roo::Dict::get_property(*map, key);
        if (!value || value->type == Roo::Value::Type::NIL)
        {
          throw Roo::TypeError(context + " requires :" + key + ".");
        }

        if (value->type != Roo::Value::Type::KEYWORD)
        {
          throw Roo::TypeError(context + " :" + key + " must be a keyword.");
        }

        return value->str();
      }

      Roo::sptr_val required_property(const Roo::sptr_val& map,
                                      const std::string& key,
                                      const std::string& context)
      {
        Roo::sptr_val value = Roo::Dict::get_property(*map, key);
        if (!value || value->type == Roo::Value::Type::NIL)
        {
          throw Roo::TypeError(context + " requires :" + key + ".");
        }
        return value;
      }

      std::optional<Color> optional_solid_fill_style_color(Roo::Context& ctx,
                                                           const Roo::sptr_val& value,
                                                           const std::string& context)
      {
        if (!value || value->type != Roo::Value::Type::MAP)
        {
          throw Roo::TypeError(context + " must be a map.");
        }

        const std::string type =
          required_keyword_property(value,
                                    std::get<std::string>(MapKey::FILL_STYLE_TYPE->value),
                                    context);
        if (type != "solid")
        {
          throw Roo::TypeError(context + " unsupported :type: " + type);
        }

        return color_from_value(
          ctx,
          required_property(value,
                            std::get<std::string>(MapKey::COLOR->value),
                            context + " :solid"),
          context + " :solid :color");
      }

      PolygonFillStyle parse_polygon_fill_style(Roo::Context& ctx,
                                                const Roo::sptr_val& value)
      {
        if (!value || value->type != Roo::Value::Type::MAP)
        {
          throw Roo::TypeError("polygon!: :fill-style must be a map.");
        }

        const std::string type =
          required_keyword_property(value,
                                    std::get<std::string>(MapKey::FILL_STYLE_TYPE->value),
                                    "polygon!: :fill-style");

        if (type == "solid")
        {
          PolygonFillStyle style;
          style.type = PolygonFillStyle::Type::SOLID;
          style.color = optional_solid_fill_style_color(ctx, value, "polygon!: :fill-style");
          return style;
        }

        if (type == "vertex-colors")
        {
          Roo::sptr_val colors_value =
            required_property(value,
                              std::get<std::string>(MapKey::COLORS->value),
                              "polygon!: :fill-style :vertex-colors");
          if (!seq_value(colors_value))
          {
            throw Roo::TypeError(
              "polygon!: :fill-style :vertex-colors :colors must be a sequence.");
          }

          PolygonFillStyle style;
          style.type = PolygonFillStyle::Type::VERTEX_COLORS;
          for (auto& color_value : Roo::get_children(*colors_value))
          {
            style.colors.push_back(
              color_from_value(ctx,
                               color_value,
                               "polygon!: :fill-style :vertex-colors :colors entry"));
          }
          return style;
        }

        throw Roo::TypeError("polygon!: unsupported :fill-style :type: " + type);
      }

      std::optional<SolidFillStyle> parse_solid_fill_style(Roo::Context& ctx,
                                                           Roo::MapSchema::Inspector& opts,
                                                           const std::string& context)
      {
        auto fill_style_value = opts.val(std::get<std::string>(MapKey::FILL_STYLE->value));
        if (!fill_style_value || fill_style_value->type == Roo::Value::Type::NIL)
        {
          return std::nullopt;
        }

        SolidFillStyle style;
        style.color = optional_solid_fill_style_color(ctx, fill_style_value, context);
        return style;
      }

      Rasterization parse_rasterization(Roo::MapSchema::Inspector& opts,
                                        const std::string& context)
      {
        auto value = opts.val(std::get<std::string>(MapKey::RASTERIZATION->value));
        if (!value || value->type == Roo::Value::Type::NIL)
        {
          return Rasterization::PIXEL;
        }
        if (value->type != Roo::Value::Type::KEYWORD)
        {
          throw Roo::TypeError(context + " :rasterization must be a keyword.");
        }

        const std::string rasterization = value->str();
        if (rasterization == "pixel") return Rasterization::PIXEL;
        if (rasterization == "smooth") return Rasterization::SMOOTH;

        throw Roo::TypeError(context + " unsupported :rasterization: " + rasterization);
      }

      LineJoin parse_line_join(Roo::MapSchema::Inspector& opts, const std::string& context)
      {
        auto value = opts.val(std::get<std::string>(MapKey::LINE_JOIN->value));
        if (!value || value->type == Roo::Value::Type::NIL)
        {
          return LineJoin::MITER;
        }
        if (value->type != Roo::Value::Type::KEYWORD)
        {
          throw Roo::TypeError(context + " :line-join must be a keyword.");
        }

        const std::string line_join = value->str();
        if (line_join == "miter") return LineJoin::MITER;
        if (line_join == "round") return LineJoin::ROUND;
        if (line_join == "bevel") return LineJoin::BEVEL;
        if (line_join == "none") return LineJoin::NONE;

        throw Roo::TypeError(context + " unsupported :line-join: " + line_join);
      }

      Uint8 image_opacity_alpha(Roo::MapSchema::Inspector& opts, Uint8 inherited_alpha = 255)
      {
        if (opts.contains(std::get<std::string>(MapKey::OPACITY->value)))
        {
          const float inherited_opacity = static_cast<float>(inherited_alpha) / 255.0f;
          return opacity_to_alpha(inherited_opacity *
                                  opts.f32(std::get<std::string>(MapKey::OPACITY->value)));
        }
        return inherited_alpha;
      }

      SDL_BlendMode erase_alpha_blend_mode()
      {
        static SDL_BlendMode mode =
          SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO,
                                     SDL_BLENDFACTOR_ONE,
                                     SDL_BLENDOPERATION_ADD,
                                     SDL_BLENDFACTOR_ZERO,
                                     SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                     SDL_BLENDOPERATION_ADD);
        return mode;
      }

      SDL_BlendMode render_blend_mode(Roo::MapSchema::Inspector& opts,
                                      const std::string& context,
                                      SDL_BlendMode fallback = SDL_BLENDMODE_BLEND)
      {
        auto value = opts.val(std::get<std::string>(MapKey::BLEND_MODE->value));
        if (!value || value->type == Roo::Value::Type::NIL) return fallback;
        if (value->type != Roo::Value::Type::KEYWORD)
        {
          throw Roo::TypeError(context + ": :blend-mode must be a keyword.");
        }

        std::string mode = value->str();
        if (mode == "blend") return SDL_BLENDMODE_BLEND;
        if (mode == "none") return SDL_BLENDMODE_NONE;
        if (mode == "erase-alpha") return erase_alpha_blend_mode();

        throw Roo::TypeError(context + ": unsupported :blend-mode: " + mode);
      }

      std::optional<Rect> intersect_clip_rect(const std::optional<Rect>& current,
                                              const Rect& requested)
      {
        if (!current) return requested;

        int x1 = std::max(current->x, requested.x);
        int y1 = std::max(current->y, requested.y);
        int x2 = std::min(current->x + current->w, requested.x + requested.w);
        int y2 = std::min(current->y + current->h, requested.y + requested.h);

        return Rect{x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
      }

      std::optional<Rect> visible_clip_rect(const std::optional<Rect>& current,
                                            const Rect& requested)
      {
        auto clip = intersect_clip_rect(current, requested);
        if (!clip || clip->w <= 0 || clip->h <= 0) return std::nullopt;
        return clip;
      }

      struct ImageTarget
      {
        Rect rect;
      };

      ImageTarget image_target_from_value(Roo::Context& ctx,
                                          Roo::sptr_val value,
                                          int default_width,
                                          int default_height,
                                          float scale,
                                          const std::string& context)
      {
        if (!value || value->type == Roo::Value::Type::NIL)
        {
          throw Roo::TypeError(context + ": options require :target or :pos.");
        }

        if (HostType::RECT.is_type_of(*value))
        {
          const Rect& rect = Roo::obj<Rect>(*value);
          return {rect};
        }

        if (HostType::POINT.is_type_of(*value))
        {
          const Point& point = Roo::obj<Point>(*value);
          return {Rect{point.round_x(),
                       point.round_y(),
                       static_cast<int>(std::round(default_width * scale)),
                       static_cast<int>(std::round(default_height * scale))}};
        }

        if (rect_like_map(value))
        {
          auto rect_value = value;
          auto coercion = HostType::RECT.coerce(ctx, rect_value);
          if (!coercion.success)
          {
            throw Roo::TypeError(context + ": :target rect must be a Rect or rect map.");
          }
          const Rect& rect = Roo::obj<Rect>(*coercion.result);
          return {rect};
        }

        auto point_value = value;
        auto coercion = HostType::POINT.coerce(ctx, point_value);
        if (!coercion.success)
        {
          throw Roo::TypeError(context + ": :target must be a Point, Rect, or map.");
        }
        const Point& point = Roo::obj<Point>(*coercion.result);
        return {Rect{point.round_x(),
                     point.round_y(),
                     static_cast<int>(std::round(default_width * scale)),
                     static_cast<int>(std::round(default_height * scale))}};
      }

      static Roo::MapSchema draw_image_opts_schema({},
                                                   {{"pos", &HostType::POINT},
                                                    {"target", &Roo::Type::ANY},
                                                    {"clip-rect", &HostType::RECT},
                                                    {"scale", &Roo::Type::NUMBER},
                                                    {"sampling", &Roo::Type::KEYWORD},
                                                    {"opacity", &Roo::Type::NUMBER},
                                                    {"mask", &Roo::Type::MAP},
                                                    {"mask-color", &HostType::COLOR},
                                                    {"blend-mode", &Roo::Type::KEYWORD},
                                                    {"rotation", &Roo::Type::NUMBER},
                                                    {"source", &HostType::RECT},
                                                    {"repeat-x?", &Roo::Type::BOOL},
                                                    {"repeat-y?", &Roo::Type::BOOL},
                                                    {"flip-x?", &Roo::Type::BOOL},
                                                    {"flip-y?", &Roo::Type::BOOL}});

      Roo::sptr_val image_options_source(const Roo::sptr_val& value)
      {
        return image_options_map(value)
                 ? value
                 : Roo::map(
                     {Roo::keyword(std::get<std::string>(MapKey::TARGET->value)), value});
      }

      std::optional<ImageDrawSpec> parse_image_draw_spec(
        Roo::Context& ctx,
        RenderContext& rc,
        SDL_Texture* texture,
        const Roo::sptr_val& source,
        Uint8 inherited_alpha,
        std::optional<Color> inherited_mask_color,
        SDL_BlendMode inherited_blend_mode,
        const std::string& context)
      {
        Roo::sptr_val map_source = image_options_source(source);
        auto opts = draw_image_opts_schema.bind(ctx, *map_source);

        float scale = opts.f32("scale", 1.0f);
        float rotation = opts.f32(std::get<std::string>(MapKey::ROTATION->value), 0.0f);
        bool flip_x = opts.boolean(std::get<std::string>(MapKey::FLIP_X->value), false);
        bool flip_y = opts.boolean(std::get<std::string>(MapKey::FLIP_Y->value), false);
        bool repeat_x = opts.boolean(std::get<std::string>(MapKey::REPEAT_X->value), false);
        bool repeat_y = opts.boolean(std::get<std::string>(MapKey::REPEAT_Y->value), false);
        Uint8 alpha = image_opacity_alpha(opts, inherited_alpha);
        std::optional<Color> mask_color =
          opts.contains(std::get<std::string>(MapKey::MASK_COLOR->value))
            ? opts.optional_obj<Color>(std::get<std::string>(MapKey::MASK_COLOR->value))
            : inherited_mask_color;
        if (mask_color)
        {
          alpha = static_cast<Uint8>(std::lround(
            static_cast<float>(alpha) * static_cast<float>(mask_color->a) / 255.0f));
        }
        SDL_BlendMode blend_mode = render_blend_mode(opts, context, inherited_blend_mode);
        std::optional<SDL_ScaleMode> sampling = std::nullopt;
        if (auto value = opts.val("sampling"); value && value->type != Roo::Value::Type::NIL)
        {
          const std::string mode = value->str();
          if (mode == "linear")
            sampling = SDL_SCALEMODE_LINEAR;
          else if (mode == "nearest")
            sampling = SDL_SCALEMODE_NEAREST;
          else
            throw Roo::TypeError(context + ": unsupported :sampling: " + mode);
        }
        std::optional<SDL_Rect> source_rect = std::nullopt;
        if (auto source_value = opts.val(std::get<std::string>(MapKey::SOURCE->value));
            source_value && source_value->type != Roo::Value::Type::NIL)
        {
          source_rect =
            opts.obj<Rect>(std::get<std::string>(MapKey::SOURCE->value)).to_SDL_rect();
        }

        int source_width = 0;
        int source_height = 0;
        get_texture_size(texture, &source_width, &source_height);
        if (source_rect)
        {
          source_width = source_rect->w;
          source_height = source_rect->h;
        }

        Roo::sptr_val target_value =
          opts.contains(std::get<std::string>(MapKey::TARGET->value))
            ? opts.val(std::get<std::string>(MapKey::TARGET->value))
            : opts.val(std::get<std::string>(MapKey::POS->value));
        ImageTarget target = image_target_from_value(ctx,
                                                     target_value,
                                                     source_width,
                                                     source_height,
                                                     scale,
                                                     context);

        std::optional<Rect> previous_clip = rc.current_clip_rect;
        std::optional<Rect> requested_clip =
          opts.optional_obj<Rect>(std::get<std::string>(MapKey::CLIP_RECT->value));
        std::optional<Rect> effective_bounds;
        if (requested_clip)
        {
          effective_bounds = visible_clip_rect(previous_clip, *requested_clip);
          if (!effective_bounds) return std::nullopt;
        }
        else if ((repeat_x || repeat_y) && previous_clip)
        {
          effective_bounds = previous_clip;
        }
        else
        {
          effective_bounds = target.rect;
        }

        SDL_FlipMode flip =
          static_cast<SDL_FlipMode>((flip_x ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE) |
                                    (flip_y ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE));

        return ImageDrawSpec{target.rect.to_SDL_rect(),
                             source_rect,
                             *effective_bounds,
                             requested_clip,
                             repeat_x,
                             repeat_y,
                             rotation,
                             flip,
                             alpha,
                             mask_color,
                             blend_mode,
                             sampling};
      }

      float projection_number(float number, const std::string& field)
      {
        if (!std::isfinite(number))
          throw Roo::TypeError("project-image!: " + field + " must be finite");
        return number;
      }

      Point3 projection_position(Roo::Context& ctx,
                                 const Roo::sptr_val& value,
                                 const std::string& field)
      {
        static Roo::MapSchema schema(
          {{"x", &Roo::Type::NUMBER}, {"y", &Roo::Type::NUMBER}, {"z", &Roo::Type::NUMBER}},
          {});
        auto position = schema.bind(ctx, *value);
        return {projection_number(position.f32("x"), field + " :x"),
                projection_number(position.f32("y"), field + " :y"),
                projection_number(position.f32("z"), field + " :z")};
      }

      Point projection_point(Roo::Context& ctx,
                             const Roo::sptr_val& value,
                             const std::string& field)
      {
        static Roo::MapSchema schema({{"x", &Roo::Type::NUMBER}, {"y", &Roo::Type::NUMBER}},
                                     {});
        auto point = schema.bind(ctx, *value);
        return {projection_number(point.f32("x"), field + " :x"),
                projection_number(point.f32("y"), field + " :y")};
      }

      Point3 projection_rotation(Roo::Context& ctx, const Roo::sptr_val& value)
      {
        if (!value || value->type == Roo::Value::Type::NIL) return {};
        static Roo::MapSchema schema({},
                                     {{"pitch", &Roo::Type::NUMBER},
                                      {"yaw", &Roo::Type::NUMBER},
                                      {"roll", &Roo::Type::NUMBER}});
        auto rotation = schema.bind(ctx, *value);
        return {projection_number(rotation.f32("pitch", 0), ":pitch"),
                projection_number(rotation.f32("yaw", 0), ":yaw"),
                projection_number(rotation.f32("roll", 0), ":roll")};
      }

      ImageProjection parse_image_projection(Roo::Context& ctx,
                                             SDL_Texture* texture,
                                             const Roo::sptr_val& value)
      {
        static Roo::MapSchema schema(
          {{"plane", &Roo::Type::MAP}, {"camera", &Roo::Type::MAP}},
          {{"source", &HostType::RECT},
           {"cell-size", &Roo::Type::NUMBER},
           {"sampling", &Roo::Type::KEYWORD}});
        static Roo::MapSchema plane_schema({{"position", &Roo::Type::MAP}},
                                           {{"size", &Roo::Type::MAP},
                                            {"pivot", &Roo::Type::MAP},
                                            {"rotation", &Roo::Type::MAP}});
        static Roo::MapSchema size_schema(
          {{"w", &Roo::Type::NUMBER}, {"h", &Roo::Type::NUMBER}},
          {});
        static Roo::MapSchema camera_schema(
          {{"position", &Roo::Type::MAP},
           {"center", &Roo::Type::MAP},
           {"focal-length", &Roo::Type::NUMBER}},
          {{"orientation", &Roo::Type::MAP}, {"near-plane", &Roo::Type::NUMBER}});
        auto options = schema.bind(ctx, *value);
        auto plane = plane_schema.bind(ctx, *options.val("plane"));
        auto camera = camera_schema.bind(ctx, *options.val("camera"));

        int texture_width = 0;
        int texture_height = 0;
        if (!get_texture_size(texture, &texture_width, &texture_height))
          throw std::runtime_error("Failed to read projected image size");
        SDL_FRect source{0,
                         0,
                         static_cast<float>(texture_width),
                         static_cast<float>(texture_height)};
        if (auto crop = options.optional_obj<Rect>("source"))
          source = to_sdl_frect(crop->to_SDL_rect());
        if (source.x < 0 || source.y < 0 || source.w <= 0 || source.h <= 0 ||
            source.x + source.w > texture_width || source.y + source.h > texture_height)
          throw Roo::TypeError("project-image!: :source must lie inside the image");

        ImageProjection projection;
        projection.source = source;
        projection.texture_width = texture_width;
        projection.texture_height = texture_height;
        projection.plane.position =
          projection_position(ctx, plane.val("position"), ":plane :position");
        projection.plane.rotation = projection_rotation(ctx, plane.val("rotation"));
        if (auto pivot = plane.val("pivot"); pivot && pivot->type != Roo::Value::Type::NIL)
          projection.plane.pivot = projection_point(ctx, pivot, ":plane :pivot");
        projection.plane.width = source.w;
        projection.plane.height = source.h;
        if (auto size = plane.val("size"); size && size->type != Roo::Value::Type::NIL)
        {
          auto dimensions = size_schema.bind(ctx, *size);
          projection.plane.width = projection_number(dimensions.f32("w"), ":plane :size :w");
          projection.plane.height =
            projection_number(dimensions.f32("h"), ":plane :size :h");
        }
        projection.camera.position =
          projection_position(ctx, camera.val("position"), ":camera :position");
        projection.camera.orientation = projection_rotation(ctx, camera.val("orientation"));
        projection.camera.center =
          projection_point(ctx, camera.val("center"), ":camera :center");
        projection.camera.focal_length =
          projection_number(camera.f32("focal-length"), ":camera :focal-length");
        projection.camera.near_plane =
          projection_number(camera.f32("near-plane", 1), ":camera :near-plane");
        projection.cell_size = projection_number(options.f32("cell-size", 16), ":cell-size");
        if (projection.plane.width <= 0 || projection.plane.height <= 0 ||
            projection.camera.focal_length <= 0 || projection.camera.near_plane <= 0 ||
            projection.cell_size <= 0)
          throw Roo::TypeError("project-image!: dimensions and distances must be positive");
        return projection;
      }

      std::optional<ImageMaskSpec> parse_image_mask(Roo::Context& ctx,
                                                    RenderContext& rc,
                                                    const Roo::sptr_val& value,
                                                    const ImageDrawSpec& draw)
      {
        if (!value || value->type == Roo::Value::Type::NIL) return std::nullopt;

        static Roo::MapSchema mask_schema({{"image", &Roo::Type::KEYWORD},
                                           {"scope", &Roo::Type::KEYWORD},
                                           {"polarity", &Roo::Type::KEYWORD}},
                                          {{"source", &HostType::RECT},
                                           {"target", &Roo::Type::ANY},
                                           {"clip-rect", &HostType::RECT},
                                           {"scale", &Roo::Type::NUMBER},
                                           {"opacity", &Roo::Type::NUMBER},
                                           {"rotation", &Roo::Type::NUMBER},
                                           {"repeat-x?", &Roo::Type::BOOL},
                                           {"repeat-y?", &Roo::Type::BOOL},
                                           {"flip-x?", &Roo::Type::BOOL},
                                           {"flip-y?", &Roo::Type::BOOL}});

        auto opts = mask_schema.bind(ctx, *value);
        const std::string scope_name = opts.val("scope")->str();
        if (scope_name != "copy" && scope_name != "projection")
        {
          throw Roo::TypeError("image!: unknown mask scope: " + scope_name);
        }
        const ImageMaskScope scope =
          scope_name == "copy" ? ImageMaskScope::COPY : ImageMaskScope::PROJECTION;
        const std::string polarity_name = opts.val("polarity")->str();
        if (polarity_name != "keep" && polarity_name != "remove")
        {
          throw Roo::TypeError("image!: unknown mask polarity: " + polarity_name);
        }
        const ImageMaskPolarity polarity =
          polarity_name == "keep" ? ImageMaskPolarity::KEEP : ImageMaskPolarity::REMOVE;

        const auto [bundle, key] = opts.val("image")->qual();
        SDL_Texture* texture = rc.asset_registry->get_image(bundle, key);
        const auto source = opts.optional_obj<Rect>("source");
        int width = source ? source->w : 0;
        int height = source ? source->h : 0;
        if (texture && !source) get_texture_size(texture, &width, &height);

        SDL_Rect target{};
        if (auto target_value = opts.val("target");
            target_value && target_value->type != Roo::Value::Type::NIL)
        {
          target = image_target_from_value(ctx,
                                           target_value,
                                           width,
                                           height,
                                           opts.f32("scale", 1.0f),
                                           "image! mask")
                     .rect.to_SDL_rect();
        }
        else if (scope == ImageMaskScope::COPY)
        {
          target = SDL_Rect{0, 0, draw.dest.w, draw.dest.h};
        }
        else
        {
          throw Roo::TypeError("image!: projection mask requires :target");
        }

        if (target.w <= 0 || target.h <= 0)
        {
          throw Roo::TypeError("image!: mask target must have positive dimensions");
        }

        const bool flip_x = opts.boolean("flip-x?", false);
        const bool flip_y = opts.boolean("flip-y?", false);
        return ImageMaskSpec{
          texture,
          source ? std::optional<SDL_Rect>(source->to_SDL_rect()) : std::nullopt,
          target,
          opts.optional_obj<Rect>("clip-rect"),
          opts.boolean("repeat-x?", false),
          opts.boolean("repeat-y?", false),
          opts.f32("rotation", 0.0f),
          static_cast<SDL_FlipMode>((flip_x ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE) |
                                    (flip_y ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE)),
          image_opacity_alpha(opts),
          scope,
          polarity};
      }

      struct ImageGeometryBatch
      {
        std::vector<float> xy;
        std::vector<SDL_FColor> colors;
        std::vector<float> uv;
        std::vector<int> indices;
        SDL_BlendMode blend_mode = SDL_BLENDMODE_BLEND;
        std::optional<SDL_ScaleMode> sampling = std::nullopt;
        size_t entries = 0;

        bool empty() const { return entries == 0; }

        void clear()
        {
          xy.clear();
          colors.clear();
          uv.clear();
          indices.clear();
          entries = 0;
        }
      };

      SDL_Rect full_texture_rect(SDL_Texture* texture)
      {
        int width = 0;
        int height = 0;
        get_texture_size(texture, &width, &height);
        return SDL_Rect{0, 0, width, height};
      }

      void append_image_geometry(ImageGeometryBatch& batch,
                                 SDL_Texture* texture,
                                 const ImageDrawSpec& spec)
      {
        SDL_Rect source = spec.source.value_or(full_texture_rect(texture));
        if (source.w <= 0 || source.h <= 0 || spec.dest.w <= 0 || spec.dest.h <= 0) return;

        const SDL_Rect texture_rect = full_texture_rect(texture);
        const float texture_w = static_cast<float>(std::max(1, texture_rect.w));
        const float texture_h = static_cast<float>(std::max(1, texture_rect.h));

        float u1 = static_cast<float>(source.x) / texture_w;
        float v1 = static_cast<float>(source.y) / texture_h;
        float u2 = static_cast<float>(source.x + source.w) / texture_w;
        float v2 = static_cast<float>(source.y + source.h) / texture_h;

        if ((spec.flip & SDL_FLIP_HORIZONTAL) != 0) std::swap(u1, u2);
        if ((spec.flip & SDL_FLIP_VERTICAL) != 0) std::swap(v1, v2);

        const float x1 = static_cast<float>(spec.dest.x);
        const float y1 = static_cast<float>(spec.dest.y);
        const float x2 = static_cast<float>(spec.dest.x + spec.dest.w);
        const float y2 = static_cast<float>(spec.dest.y + spec.dest.h);
        const int base = static_cast<int>(batch.xy.size() / 2);
        const Color rgb = spec.mask_color.value_or(Color{255, 255, 255});
        const SDL_FColor color{static_cast<float>(rgb.r) / 255.0f,
                               static_cast<float>(rgb.g) / 255.0f,
                               static_cast<float>(rgb.b) / 255.0f,
                               static_cast<float>(spec.alpha) / 255.0f};

        batch.xy.insert(batch.xy.end(), {x1, y1, x2, y1, x2, y2, x1, y2});
        batch.uv.insert(batch.uv.end(), {u1, v1, u2, v1, u2, v2, u1, v2});
        batch.colors.insert(batch.colors.end(), {color, color, color, color});
        batch.indices.insert(batch.indices.end(),
                             {base, base + 1, base + 2, base, base + 2, base + 3});
        batch.entries++;
      }

      bool flush_image_geometry_batch(RenderContext& rc,
                                      SDL_Texture* texture,
                                      ImageGeometryBatch& batch)
      {
        if (batch.empty()) return true;
        SDLRenderGeometryRawFn render_geometry_raw = sdl_render_geometry_raw_fn();
        if (!render_geometry_raw) return false;

        SDL_ScaleMode previous_sampling;
        if (batch.sampling && (!SDL_GetTextureScaleMode(texture, &previous_sampling) ||
                               !SDL_SetTextureScaleMode(texture, *batch.sampling)))
        {
          throw std::runtime_error("Failed to set image sampling");
        }

        if (batch.blend_mode != SDL_BLENDMODE_BLEND)
        {
          SDL_SetTextureBlendMode(texture, batch.blend_mode);
        }

        bool rendered = render_geometry_raw(rc.renderer,
                                            texture,
                                            batch.xy.data(),
                                            static_cast<int>(sizeof(float) * 2),
                                            batch.colors.data(),
                                            static_cast<int>(sizeof(SDL_FColor)),
                                            batch.uv.data(),
                                            static_cast<int>(sizeof(float) * 2),
                                            static_cast<int>(batch.xy.size() / 2),
                                            batch.indices.data(),
                                            static_cast<int>(batch.indices.size()),
                                            static_cast<int>(sizeof(int)));

        if (batch.sampling) SDL_SetTextureScaleMode(texture, previous_sampling);

        if (batch.blend_mode != SDL_BLENDMODE_BLEND)
        {
          SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        }
        batch.clear();
        return rendered;
      }
    } // namespace

    /** RenderOntoImageBang - pixils.render/onto-image! */
    FUNC_IMPL(
      RenderOntoImageBang,
      MULTI_SIG((FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::FUNCTION)),
                 EXEC_DISPATCH(&RenderOntoImageBang::exec_render_onto_image)),
                (FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::MAP), (&Roo::Type::FUNCTION)),
                 EXEC_DISPATCH(&RenderOntoImageBang::exec_render_onto_image_with_opts))));

    EXEC_BODY(RenderOntoImageBang, exec_render_onto_image)
    {
      Roo::sptr_val_v args_with_opts{args[0], Roo::map({}), args[1]};
      return this->exec_render_onto_image_with_opts(ctx, args_with_opts);
    }

    EXEC_BODY(RenderOntoImageBang, exec_render_onto_image_with_opts)
    {
      static Roo::MapSchema onto_image_opts_schema(
        {},
        {{"clear", &HostType::COLOR}, {"readback?", &Roo::Type::BOOL}});

      auto [bundle_id, resource_id] = parse_resource_keyword(args[0]);
      auto opts = onto_image_opts_schema.bind(ctx, *args[1]);

      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      if (!rc.renderer)
      {
        throw std::runtime_error("Cannot render onto image without an SDL renderer");
      }

      std::optional<bool> readback = opts.contains("readback?")
                                       ? std::optional<bool>(opts.boolean("readback?"))
                                       : std::nullopt;
      const Dimension size = rc.asset_registry->generated_image_size(bundle_id, resource_id);
      auto update =
        rc.asset_registry->update_generated_image(bundle_id, resource_id, size, readback);

      {
        RenderTargetGuard target_guard(rc, update.texture);

        if (auto clear = opts.optional_obj<Color>("clear"))
        {
          SDL_SetRenderDrawColor(rc.renderer, clear->r, clear->g, clear->b, clear->a);
          SDL_RenderClear(rc.renderer);
        }
        SDL_SetRenderDrawColor(rc.renderer, 0xff, 0xff, 0xff, 0xff);

        Roo::sptr_val_v callback_args;
        args[2]->exec().execute(ctx, callback_args);

        if (update.readback)
        {
          SurfacePtr surface(read_render_target_surface(rc.renderer, size),
                             SDL_DestroySurface);
          SDL_Surface* committed_surface = surface.get();
          rc.asset_registry->replace_generated_image_source(bundle_id,
                                                            resource_id,
                                                            committed_surface);
          if (committed_surface) surface.release();
        }
      }

      return args[0];
    }

    /** DrawImageBang - pixils.render/image! */
    FUNC_IMPL(DrawImageBang,
              MULTI_SIG((FN_ARGS((&Roo::Type::KEYWORD), (&HostType::POINT)),
                         EXEC_DISPATCH(&DrawImageBang::exec_draw_img)),
                        (FN_ARGS((&Roo::Type::KEYWORD), (&HostType::RECT)),
                         EXEC_DISPATCH(&DrawImageBang::exec_draw_img)),
                        (FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&DrawImageBang::exec_draw_img))));

    EXEC_BODY(DrawImageBang, exec_draw_img)
    {
      if (args[0]->type == Roo::Value::Type::KEYWORD)
      {
        auto [asset_bundle, asset_key] = args.front()->qual();

        RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

        SDL_Texture* texture = rc.asset_registry->get_image(asset_bundle, asset_key);
        if (!texture) return Roo::Constant::NIL;

        if (auto spec = parse_image_draw_spec(ctx,
                                              rc,
                                              texture,
                                              args[1],
                                              255,
                                              std::nullopt,
                                              SDL_BLENDMODE_BLEND,
                                              "image!"))
        {
          SDL_Texture* draw_texture =
            spec->mask_color ? rc.asset_registry->get_alpha_mask(rc, asset_bundle, asset_key)
                             : texture;
          const Roo::sptr_val options = image_options_source(args[1]);
          const Roo::sptr_val mask_value = Roo::Dict::get_property(*options, "mask");
          if (auto mask = parse_image_mask(ctx, rc, mask_value, *spec))
          {
            render_masked_image(rc, draw_texture, *spec, *mask);
          }
          else
          {
            render_image_spec(rc, draw_texture, *spec);
          }
        }
      }

      return Roo::Constant::NIL;
    }

    /** ProjectImageBang - pixils.render/project-image! */
    FUNC_IMPL(ProjectImageBang,
              SIG((FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&ProjectImageBang::exec_project_image))));

    EXEC_BODY(ProjectImageBang, exec_project_image)
    {
      auto [bundle, key] = parse_resource_keyword(args[0]);
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      SDL_Texture* texture = rc.asset_registry->get_image(bundle, key);
      if (!texture) return Roo::Constant::NIL;

      ImageProjection projection = parse_image_projection(ctx, texture, args[1]);
      std::optional<SDL_ScaleMode> sampling;
      if (auto value = Roo::Dict::get_property(*args[1], "sampling");
          value && value->type != Roo::Value::Type::NIL)
      {
        const std::string mode = value->str();
        if (mode == "nearest")
          sampling = SDL_SCALEMODE_NEAREST;
        else if (mode == "linear")
          sampling = SDL_SCALEMODE_LINEAR;
        else
          throw Roo::TypeError("project-image!: unsupported :sampling: " + mode);
      }
      render_projected_image(rc, texture, projection, sampling);
      return Roo::Constant::NIL;
    }

    FUNC_IMPL(ProjectPoint,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&ProjectPoint::exec_project_point))));

    EXEC_BODY(ProjectPoint, exec_project_point)
    {
      static Roo::MapSchema options_schema(
        {{"plane", &Roo::Type::MAP}, {"camera", &Roo::Type::MAP}}, {});
      static Roo::MapSchema plane_schema({{"position", &Roo::Type::MAP}},
                                         {{"pivot", &Roo::Type::MAP},
                                          {"rotation", &Roo::Type::MAP}});
      static Roo::MapSchema camera_schema(
        {{"position", &Roo::Type::MAP},
         {"center", &Roo::Type::MAP},
         {"focal-length", &Roo::Type::NUMBER}},
        {{"orientation", &Roo::Type::MAP}, {"near-plane", &Roo::Type::NUMBER}});
      auto options = options_schema.bind(ctx, *args[1]);
      auto authored_plane = plane_schema.bind(ctx, *options.val("plane"));
      auto authored_camera = camera_schema.bind(ctx, *options.val("camera"));
      ImagePlane plane;
      plane.position = projection_position(ctx, authored_plane.val("position"),
                                           ":plane :position");
      plane.rotation = projection_rotation(ctx, authored_plane.val("rotation"));
      if (auto pivot = authored_plane.val("pivot");
          pivot && pivot->type != Roo::Value::Type::NIL)
        plane.pivot = projection_point(ctx, pivot, ":plane :pivot");
      ProjectionCamera camera;
      camera.position = projection_position(ctx, authored_camera.val("position"),
                                            ":camera :position");
      camera.orientation = projection_rotation(ctx, authored_camera.val("orientation"));
      camera.center = projection_point(ctx, authored_camera.val("center"),
                                       ":camera :center");
      camera.focal_length = projection_number(authored_camera.f32("focal-length"),
                                              ":camera :focal-length");
      camera.near_plane = projection_number(authored_camera.f32("near-plane", 1),
                                            ":camera :near-plane");
      if (camera.focal_length <= 0 || camera.near_plane <= 0)
        throw Roo::TypeError("project-point: camera distances must be positive");
      auto screen = Pixils::project_point(projection_point(ctx, args[0], "point"),
                                          plane, camera);
      if (!screen) return Roo::Constant::NIL;
      auto result = Roo::map({});
      Roo::Dict::set_property(result, Roo::keyword("x"), Roo::number(screen->x));
      Roo::Dict::set_property(result, Roo::keyword("y"), Roo::number(screen->y));
      return result;
    }

    FUNC_IMPL(
      DrawImagesBang,
      MULTI_SIG((FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::ANY)),
                 EXEC_DISPATCH(&DrawImagesBang::exec_draw_imgs)),
                (FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::ANY), (&Roo::Type::MAP)),
                 EXEC_DISPATCH(&DrawImagesBang::exec_draw_imgs_with_opts))));

    EXEC_BODY(DrawImagesBang, exec_draw_imgs)
    {
      Roo::sptr_val_v opt_args = args;
      opt_args.push_back(Roo::map({}));
      return this->exec_draw_imgs_with_opts(ctx, opt_args);
    }

    EXEC_BODY(DrawImagesBang, exec_draw_imgs_with_opts)
    {
      static Roo::MapSchema draw_images_opts_schema({},
                                                    {{"clip-rect", &HostType::RECT},
                                                     {"opacity", &Roo::Type::NUMBER},
                                                     {"mask", &Roo::Type::MAP},
                                                     {"mask-color", &HostType::COLOR},
                                                     {"blend-mode", &Roo::Type::KEYWORD}});

      auto [asset_bundle, asset_key] = args.front()->qual();
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      SDL_Texture* texture = rc.asset_registry->get_image(asset_bundle, asset_key);
      if (!texture) return Roo::number(0);

      if (!seq_value(args[1]))
      {
        throw Roo::TypeError("images!: entries must be a sequence.");
      }

      auto opts = draw_images_opts_schema.bind(ctx, *args.back());
      Uint8 inherited_alpha = image_opacity_alpha(opts);
      std::optional<Color> inherited_mask_color = opts.optional_obj<Color>("mask-color");
      Roo::sptr_val inherited_mask = opts.val("mask");
      SDL_BlendMode inherited_blend_mode = render_blend_mode(opts, "images!");

      std::optional<Rect> previous_clip = rc.current_clip_rect;
      std::optional<Rect> requested_clip =
        opts.optional_obj<Rect>(std::get<std::string>(MapKey::CLIP_RECT->value));
      if (requested_clip)
      {
        auto effective_clip = visible_clip_rect(previous_clip, *requested_clip);
        if (!effective_clip) return Roo::number(0);
        rc.set_clip_rect(effective_clip);
      }

      ImageGeometryBatch batch;
      SDL_Texture* batch_texture = nullptr;
      size_t submitted = 0;
      SDLRenderGeometryRawFn render_geometry_raw = sdl_render_geometry_raw_fn();

      auto flush_batch = [&]()
      {
        if (!batch.empty() && !flush_image_geometry_batch(rc, batch_texture, batch))
        {
          batch.clear();
        }
      };

      try
      {
        for (auto& entry : Roo::get_children(*args[1]))
        {
          auto spec = parse_image_draw_spec(ctx,
                                            rc,
                                            texture,
                                            entry,
                                            inherited_alpha,
                                            inherited_mask_color,
                                            inherited_blend_mode,
                                            "images!");
          if (!spec) continue;

          SDL_Texture* draw_texture =
            spec->mask_color ? rc.asset_registry->get_alpha_mask(rc, asset_bundle, asset_key)
                             : texture;
          const Roo::sptr_val mask_value = dict_contains(entry, "mask")
                                             ? Roo::Dict::get_property(*entry, "mask")
                                             : inherited_mask;
          auto mask = parse_image_mask(ctx, rc, mask_value, *spec);

          if (mask)
          {
            flush_batch();
            render_masked_image(rc, draw_texture, *spec, *mask);
            submitted++;
          }
          else if (render_geometry_raw && spec->geometry_supported())
          {
            if (!batch.empty() &&
                (batch.blend_mode != spec->blend_mode || batch.sampling != spec->sampling ||
                 batch_texture != draw_texture))
            {
              flush_batch();
            }
            batch_texture = draw_texture;
            batch.blend_mode = spec->blend_mode;
            batch.sampling = spec->sampling;
            append_image_geometry(batch, draw_texture, *spec);
            submitted++;
          }
          else
          {
            flush_batch();
            render_image_spec(rc, draw_texture, *spec);
            submitted++;
          }
        }
        flush_batch();
      }
      catch (...)
      {
        if (requested_clip) rc.set_clip_rect(previous_clip);
        throw;
      }

      if (requested_clip) rc.set_clip_rect(previous_clip);
      return Roo::number(static_cast<int>(submitted));
    }

    /* DrawLineBang - line! */
    FUNC_IMPL(DrawLineBang,
              MULTI_SIG((FN_ARGS((&HostType::POINT), (&HostType::POINT)),
                         EXEC_DISPATCH(&DrawLineBang::exec_draw_line)),
                        (FN_ARGS((&HostType::POINT), (&HostType::POINT), (&Roo::Type::ANY)),
                         EXEC_DISPATCH(&DrawLineBang::exec_draw_line))));

    EXEC_BODY(DrawLineBang, exec_draw_line)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      const Point& from = Roo::obj<Point>(*args[0]);
      const Point& to = Roo::obj<Point>(*args[1]);
      float stroke_width = 1.0f;

      static Roo::MapSchema line_opts(
        {},
        {{std::get<std::string>(MapKey::COLOR->value), &HostType::COLOR},
         {std::get<std::string>(MapKey::STROKE_WIDTH->value), &Roo::Type::NUMBER}});

      if (args.size() == 3 && Roo::is_truthy(*args[2]))
      {
        if (dict_contains(args[2], std::get<std::string>(MapKey::COLOR->value)) ||
            dict_contains(args[2], std::get<std::string>(MapKey::STROKE_WIDTH->value)))
        {
          auto opts = line_opts.bind(ctx, *args[2]);
          auto color = opts.optional_obj<Color>(std::get<std::string>(MapKey::COLOR->value));
          if (color)
          {
            SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);
          }
          stroke_width = opts.f32(std::get<std::string>(MapKey::STROKE_WIDTH->value), 1.0f);
        }
        else
        {
          Roo::sptr_val color_value = args[2];
          if (!HostType::COLOR.is_type_of(*color_value))
          {
            auto coercion = HostType::COLOR.coerce(ctx, color_value);
            if (!coercion.success)
            {
              throw Roo::TypeError("line!: third argument must be a color or options map.");
            }
            color_value = coercion.result;
          }
          const Color& color = Roo::obj<Color>(*color_value);
          SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
        }
      }

      if (stroke_width <= 0.0f) return Roo::Constant::NIL;

      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      draw_stroked_segment(rc.renderer, from, to, stroke_width);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);

      return Roo::Constant::NIL;
    }

    /* DrawCircleBang - circle! */
    FUNC_IMPL(DrawCircleBang,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&DrawCircleBang::exec_draw_circle))));

    EXEC_BODY(DrawCircleBang, exec_draw_circle)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      static Roo::MapSchema circle_schema(
        {{"x", &Roo::Type::NUMBER}, {"y", &Roo::Type::NUMBER}, {"r", &Roo::Type::NUMBER}});
      static Roo::MapSchema opts_schema(
        {},
        {{std::get<std::string>(MapKey::COLOR->value), &HostType::COLOR},
         {std::get<std::string>(MapKey::FILL->value), &Roo::Type::BOOL},
         {std::get<std::string>(MapKey::FILL_STYLE->value), &Roo::Type::MAP},
         {std::get<std::string>(MapKey::RASTERIZATION->value), &Roo::Type::ANY}});

      auto circle = circle_schema.bind(ctx, *args[0]);
      auto opts = opts_schema.bind(ctx, *args[1]);

      const int cx = circle.i32("x");
      const int cy = circle.i32("y");
      const int radius = circle.i32("r");
      if (radius < 0) return Roo::Constant::NIL;

      auto color_opt = opts.val(std::get<std::string>(MapKey::COLOR->value));
      auto fill_opt = opts.val(std::get<std::string>(MapKey::FILL->value));
      std::optional<SolidFillStyle> fill_style =
        parse_solid_fill_style(ctx, opts, "circle!: :fill-style");
      Rasterization rasterization = parse_rasterization(opts, "circle!");
      const bool fill_shape = Roo::is_truthy(*fill_opt);

      std::optional<Color> explicit_draw_color = std::nullopt;
      if (Roo::is_truthy(*color_opt))
      {
        const Color& color = Roo::obj<Color>(*color_opt);
        explicit_draw_color = color;
        SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
      }

      if (fill_style && Roo::is_truthy(*color_opt) && fill_shape)
      {
        throw Roo::TypeError(
          "circle!: use either top-level :color or :fill-style for fill.");
      }

      if (fill_shape && fill_style && fill_style->color)
      {
        const Color& color = *fill_style->color;
        explicit_draw_color = color;
        SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
      }

      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      const Color draw_color =
        explicit_draw_color.value_or(current_render_color(rc.renderer));
      if (fill_shape)
      {
        if (rasterization == Rasterization::SMOOTH)
        {
          draw_smooth_filled_circle(rc.renderer, cx, cy, radius, draw_color);
        }
        else
        {
          draw_filled_circle(rc.renderer, cx, cy, radius);
        }
      }
      else
      {
        if (rasterization == Rasterization::SMOOTH)
        {
          draw_smooth_circle_outline(rc.renderer, cx, cy, radius, draw_color);
        }
        else
        {
          draw_circle_outline(rc.renderer, cx, cy, radius);
        }
      }
      SDL_SetRenderDrawColor(rc.renderer,
                             draw_color.r,
                             draw_color.g,
                             draw_color.b,
                             draw_color.a);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);

      return Roo::Constant::NIL;
    }

    /* DrawEllipseBang - ellipse! */
    FUNC_IMPL(DrawEllipseBang,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&DrawEllipseBang::exec_draw_ellipse))));

    EXEC_BODY(DrawEllipseBang, exec_draw_ellipse)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      static Roo::MapSchema ellipse_schema({{"x", &Roo::Type::NUMBER},
                                            {"y", &Roo::Type::NUMBER},
                                            {"rx", &Roo::Type::NUMBER},
                                            {"ry", &Roo::Type::NUMBER}});
      static Roo::MapSchema opts_schema(
        {},
        {{std::get<std::string>(MapKey::COLOR->value), &HostType::COLOR},
         {std::get<std::string>(MapKey::FILL->value), &Roo::Type::BOOL},
         {std::get<std::string>(MapKey::FILL_STYLE->value), &Roo::Type::MAP},
         {std::get<std::string>(MapKey::RASTERIZATION->value), &Roo::Type::ANY}});

      auto ellipse = ellipse_schema.bind(ctx, *args[0]);
      auto opts = opts_schema.bind(ctx, *args[1]);

      const int cx = ellipse.i32("x");
      const int cy = ellipse.i32("y");
      const int rx = ellipse.i32("rx");
      const int ry = ellipse.i32("ry");
      if (rx < 0 || ry < 0) return Roo::Constant::NIL;

      auto color_opt = opts.val(std::get<std::string>(MapKey::COLOR->value));
      auto fill_opt = opts.val(std::get<std::string>(MapKey::FILL->value));
      std::optional<SolidFillStyle> fill_style =
        parse_solid_fill_style(ctx, opts, "ellipse!: :fill-style");
      Rasterization rasterization = parse_rasterization(opts, "ellipse!");
      const bool fill_shape = Roo::is_truthy(*fill_opt);

      std::optional<Color> explicit_draw_color = std::nullopt;
      if (Roo::is_truthy(*color_opt))
      {
        const Color& color = Roo::obj<Color>(*color_opt);
        explicit_draw_color = color;
        SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
      }

      if (fill_style && Roo::is_truthy(*color_opt) && fill_shape)
      {
        throw Roo::TypeError(
          "ellipse!: use either top-level :color or :fill-style for fill.");
      }

      if (fill_shape && fill_style && fill_style->color)
      {
        const Color& color = *fill_style->color;
        explicit_draw_color = color;
        SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
      }

      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      const Color draw_color =
        explicit_draw_color.value_or(current_render_color(rc.renderer));
      if (fill_shape)
      {
        if (rasterization == Rasterization::SMOOTH)
        {
          draw_smooth_filled_ellipse(rc.renderer, cx, cy, rx, ry, draw_color);
        }
        else
        {
          draw_filled_ellipse(rc.renderer, cx, cy, rx, ry);
        }
      }
      else
      {
        if (rasterization == Rasterization::SMOOTH)
        {
          draw_smooth_ellipse_outline(rc.renderer, cx, cy, rx, ry, draw_color);
        }
        else
        {
          draw_ellipse_outline(rc.renderer, cx, cy, rx, ry);
        }
      }
      SDL_SetRenderDrawColor(rc.renderer,
                             draw_color.r,
                             draw_color.g,
                             draw_color.b,
                             draw_color.a);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);

      return Roo::Constant::NIL;
    }

    /* DrawPolygonbang - polygon! */
    FUNC_IMPL(DrawPolygonBang,
              MULTI_SIG((FN_ARGS((&HostType::VECTOR_OF_POINT)),
                         EXEC_DISPATCH(&DrawPolygonBang::exec_polygon)),
                        (FN_ARGS((&HostType::VECTOR_OF_POINT), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&DrawPolygonBang::exec_polygon_with_opts))));

    Roo::MapSchema polygon_opts(
      {},
      {{std::get<std::string>(MapKey::CLOSE->value), &Roo::Type::BOOL},
       {std::get<std::string>(MapKey::ROTATION->value), &Roo::Type::NUMBER},
       {std::get<std::string>(MapKey::OFFSET->value), &HostType::POINT},
       {std::get<std::string>(MapKey::COLOR->value), &HostType::COLOR},
       {std::get<std::string>(MapKey::FILL->value), &Roo::Type::BOOL},
       {std::get<std::string>(MapKey::FILL_STYLE->value), &Roo::Type::MAP},
       {std::get<std::string>(MapKey::BLEND_MODE->value), &Roo::Type::KEYWORD},
       {std::get<std::string>(MapKey::LINE_JOIN->value), &Roo::Type::ANY},
       {std::get<std::string>(MapKey::RASTERIZATION->value), &Roo::Type::ANY},
       {std::get<std::string>(MapKey::STROKE_WIDTH->value), &Roo::Type::NUMBER},
       {std::get<std::string>(MapKey::SCALE->value), &Roo::Type::NUMBER}});

    EXEC_BODY(DrawPolygonBang, exec_polygon)
    {
      Roo::sptr_val_v opt_args = args;
      opt_args.push_back(Roo::map({}));
      return this->exec_polygon_with_opts(ctx, opt_args);
    }

    EXEC_BODY(DrawPolygonBang, exec_polygon_with_opts)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      auto opts = polygon_opts.bind(ctx, *args.back());

      Roo::sptr_val& polygon = args.front();
      Roo::sptr_val_v points = Roo::get_children(*polygon);

      bool close_shape = opts.boolean(std::get<std::string>(MapKey::CLOSE->value), false);

      float rotation = opts.f32(std::get<std::string>(MapKey::ROTATION->value), 0.0f);
      float scale = opts.f32(std::get<std::string>(MapKey::SCALE->value), 1.0f);
      std::optional<Color> color =
        opts.optional_obj<Color>(std::get<std::string>(MapKey::COLOR->value));
      std::optional<PolygonFillStyle> fill_style = std::nullopt;
      if (auto fill_style_value = opts.val(std::get<std::string>(MapKey::FILL_STYLE->value));
          fill_style_value && fill_style_value->type != Roo::Value::Type::NIL)
      {
        fill_style = parse_polygon_fill_style(ctx, fill_style_value);
      }
      bool fill_shape = opts.boolean(std::get<std::string>(MapKey::FILL->value), false);
      const bool explicit_stroke_width =
        opts.contains(std::get<std::string>(MapKey::STROKE_WIDTH->value));
      float stroke_width = opts.f32(std::get<std::string>(MapKey::STROKE_WIDTH->value),
                                    fill_shape ? 0.0f : 1.0f);
      LineJoin line_join = parse_line_join(opts, "polygon!");
      Rasterization rasterization = parse_rasterization(opts, "polygon!");
      SDL_BlendMode blend_mode = render_blend_mode(opts, "polygon!");

      const Point& offset =
        opts.obj<Point>(std::get<std::string>(MapKey::OFFSET->value), POINT__ZERO_ZERO);

      if (color)
      {
        SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);
      }

      if (fill_style && color && fill_shape && !explicit_stroke_width)
      {
        throw Roo::TypeError(
          "polygon!: use either top-level :color or :fill-style for a filled polygon.");
      }

      std::vector<Point> pts;
      if (points.size() > 0)
      {
        pts.reserve(points.size());
        for (auto& poly_pt : points)
        {
          pts.push_back((Roo::obj<Point>(*poly_pt) * scale)
                          .rotate(POINT__ZERO_ZERO, rotation)
                          .plus(offset.x, offset.y));
        }

        if (fill_shape)
        {
          std::vector<float> intersections;
          SDL_SetRenderDrawBlendMode(rc.renderer, blend_mode);
          if (fill_style && fill_style->type == PolygonFillStyle::Type::VERTEX_COLORS)
          {
            if (fill_style->colors.size() != pts.size())
            {
              throw Roo::TypeError(
                "polygon!: :fill-style :vertex-colors :colors count must match points.");
            }
            draw_filled_vertex_colored_polygon(rc, pts, fill_style->colors);
          }
          else
          {
            if (fill_style && fill_style->type == PolygonFillStyle::Type::SOLID &&
                fill_style->color)
            {
              const Color& fill_color = *fill_style->color;
              SDL_SetRenderDrawColor(rc.renderer,
                                     fill_color.r,
                                     fill_color.g,
                                     fill_color.b,
                                     fill_color.a);
            }
            draw_filled_polygon(rc.renderer, pts, intersections);
          }
          if (color)
          {
            SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);
          }
          if (rasterization == Rasterization::SMOOTH)
          {
            draw_smooth_stroked_polyline(rc.renderer,
                                         pts,
                                         true,
                                         stroke_width,
                                         current_render_color(rc.renderer));
          }
          else
          {
            draw_stroked_polyline(rc.renderer, pts, true, stroke_width, line_join);
          }
          SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
        }
        else
        {
          SDL_SetRenderDrawBlendMode(rc.renderer, blend_mode);
          if (rasterization == Rasterization::SMOOTH)
          {
            draw_smooth_stroked_polyline(rc.renderer,
                                         pts,
                                         close_shape,
                                         stroke_width,
                                         current_render_color(rc.renderer));
          }
          else
          {
            draw_stroked_polyline(rc.renderer, pts, close_shape, stroke_width, line_join);
          }
          SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
        }
      }

      return Roo::Constant::NIL;
    }

    /* DrawRectBang - rect! */
    FUNC_IMPL(DrawRectBang,
              MULTI_SIG((FN_ARGS((&HostType::RECT), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&DrawRectBang::exec_draw_rect)),
                        (FN_ARGS((&HostType::POINT), (&HostType::POINT), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&DrawRectBang::exec_draw_rect_from_points))));

    EXEC_BODY(DrawRectBang, exec_draw_rect)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const Rect& hrect = Roo::obj<Rect>(*args[0]);
      const Point top_left = hrect.top_left();
      const Point bottom_right = hrect.bottom_right();

      static Roo::MapSchema opts_schema(
        {},
        {{"color", &HostType::COLOR}, {"fill", &Roo::Type::BOOL}});

      auto opts = opts_schema.bind(ctx, *args[1]);

      auto color_opt = opts.val("color");
      auto fill_opt = opts.val("fill");

      if (Roo::is_truthy(*color_opt))
      {
        const Color& color = Roo::obj<Color>(*color_opt);
        SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);
      }

      const Point wh = bottom_right - top_left;

      SDL_Rect rect = {top_left.round_x(), top_left.round_y(), wh.round_x(), wh.round_y()};

      if (Roo::is_truthy(*fill_opt))
      {
        SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
        render_fill_rect(rc.renderer, &rect);
        SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
      }
      else
      {
        if (rect.w > 0 && rect.h > 0)
        {
          SDL_Rect top = {rect.x, rect.y, rect.w, 1};
          SDL_Rect bottom = {rect.x, rect.y + rect.h - 1, rect.w, 1};
          SDL_Rect left = {rect.x, rect.y, 1, rect.h};
          SDL_Rect right = {rect.x + rect.w - 1, rect.y, 1, rect.h};

          SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
          render_fill_rect(rc.renderer, &top);
          render_fill_rect(rc.renderer, &bottom);
          render_fill_rect(rc.renderer, &left);
          render_fill_rect(rc.renderer, &right);
          SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
        }
      }

      return Roo::Constant::NIL;
    }

    EXEC_BODY(DrawRectBang, exec_draw_rect_from_points)
    {
      const Point& top_left = Roo::obj<Point>(*args[0]);
      const Point& bottom_right = Roo::obj<Point>(*args[1]);

      Roo::sptr_val_v n_args{
        RectAdapter::make_unique(Rect{static_cast<int>(top_left.x),
                                      static_cast<int>(top_left.y),
                                      static_cast<int>(bottom_right.x - top_left.x),
                                      static_cast<int>(bottom_right.y - top_left.y)}),
        args[2]};

      return exec_draw_rect(ctx, n_args);
    }

    /* RenderTextBang - text! */
    FUNC_IMPL(
      RenderTextBang,
      MULTI_SIG((FN_ARGS((&Roo::Type::STRING), (&HostType::POINT)),
                 EXEC_DISPATCH(&RenderTextBang::exec_text_no_opts)),
                (FN_ARGS((&Roo::Type::STRING), (&HostType::POINT), (&Roo::Type::MAP)),
                 EXEC_DISPATCH(&RenderTextBang::exec_text))));

    static Roo::sptr_val make_rect_map(int x, int y, int w, int h)
    {
      auto map = Roo::map({});
      auto vx = Roo::number(x);
      auto vy = Roo::number(y);
      auto vw = Roo::number(w);
      auto vh = Roo::number(h);
      Roo::Dict::set_property(map, Roo::keyword("x"), vx);
      Roo::Dict::set_property(map, Roo::keyword("y"), vy);
      Roo::Dict::set_property(map, Roo::keyword("w"), vw);
      Roo::Dict::set_property(map, Roo::keyword("h"), vh);
      return map;
    }

    EXEC_BODY(RenderTextBang, exec_text_no_opts)
    {
      Roo::sptr_val_v full_args = args;
      full_args.push_back(Roo::map({}));
      return this->exec_text(ctx, full_args);
    }

    EXEC_BODY(RenderTextBang, exec_text)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const std::string text = *args[0] == *Roo::Constant::NIL ? "nil" : args[0]->str();
      const Point& pos = Roo::obj<Point>(*args[1]);
      auto text_op = Runtime::resolve_text_render_op(ctx, rc, args[2]);
      if (!text_op) return Roo::Constant::NIL;

      SDL_Rect bounds = Text::render_text(rc, *text_op, text, pos.round_x(), pos.round_y());
      return make_rect_map(bounds.x, bounds.y, bounds.w, bounds.h);
    }

    /* TextMetrics - pixils.render/text-metrics */
    FUNC_IMPL(TextMetrics,
              MULTI_SIG((FN_ARGS((&Roo::Type::STRING)),
                         EXEC_DISPATCH(&TextMetrics::exec_metrics_no_opts)),
                        (FN_ARGS((&Roo::Type::STRING), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&TextMetrics::exec_metrics))));

    EXEC_BODY(TextMetrics, exec_metrics_no_opts)
    {
      Roo::sptr_val_v full_args = args;
      full_args.push_back(Roo::map({}));
      return this->exec_metrics(ctx, full_args);
    }

    EXEC_BODY(TextMetrics, exec_metrics)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const std::string& text = args[0]->str();
      auto text_op = Runtime::resolve_text_render_op(ctx, rc, args[1]);
      if (!text_op) return Roo::Constant::NIL;

      auto metrics = Text::measure_text(rc, *text_op, text);
      Roo::sptr_val_v x_positions;
      x_positions.reserve(metrics.x_positions.size());
      for (const int x : metrics.x_positions)
      {
        x_positions.push_back(Roo::number(x));
      }

      auto result = Roo::map({});
      Roo::Dict::set_property(result, Roo::keyword("w"), Roo::number(metrics.size.w));
      Roo::Dict::set_property(result, Roo::keyword("h"), Roo::number(metrics.size.h));
      Roo::Dict::set_property(result,
                              Roo::keyword("line-height"),
                              Roo::number(metrics.line_height));
      Roo::Dict::set_property(result, Roo::keyword("x-positions"), Roo::vector(x_positions));
      return result;
    }

    /* TextSize - text-size */
    FUNC_IMPL(TextSize,
              MULTI_SIG((FN_ARGS((&Roo::Type::STRING)),
                         EXEC_DISPATCH(&TextSize::exec_size_no_opts)),
                        (FN_ARGS((&Roo::Type::STRING), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&TextSize::exec_size))));

    EXEC_BODY(TextSize, exec_size_no_opts)
    {
      Roo::sptr_val_v full_args = args;
      full_args.push_back(Roo::map({}));
      return this->exec_size(ctx, full_args);
    }

    EXEC_BODY(TextSize, exec_size)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const std::string& text =
        *args[0] == *Roo::Constant::NIL ? args[0]->to_string() : args[0]->str();
      auto text_op = Runtime::resolve_text_render_op(ctx, rc, args[1]);
      if (!text_op) return Roo::Constant::NIL;

      SDL_Rect size = Text::calculate_rendered_size(rc, *text_op, text);

      auto map = Roo::map({});
      auto vw = Roo::number(size.w);
      auto vh = Roo::number(size.h);
      Roo::Dict::set_property(map, Roo::keyword("w"), vw);
      Roo::Dict::set_property(map, Roo::keyword("h"), vh);
      return map;
    }

    /* UseColorBang */
    FUNC_IMPL(UseColorBang,
              MULTI_SIG((FN_ARGS((&HostType::COLOR)),
                         EXEC_DISPATCH(&UseColorBang::exec_use_color)),
                        (FN_ARGS((&Roo::Type::NUMBER),
                                 (&Roo::Type::NUMBER),
                                 (&Roo::Type::NUMBER),
                                 (&Roo::Type::NUMBER)),
                         EXEC_DISPATCH(&UseColorBang::exec_use_color_num))));

    EXEC_BODY(UseColorBang, exec_use_color)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const Color& color = Roo::obj<Color>(*args[0]);
      SDL_SetRenderDrawColor(rc.renderer, color.r, color.g, color.b, color.a);

      return Roo::Constant::NIL;
    }

    EXEC_BODY(UseColorBang, exec_use_color_num)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

      const int r = args[0]->num().get_int();
      const int g = args[1]->num().get_int();
      const int b = args[2]->num().get_int();
      const int a = args[3]->num().get_int();

      SDL_SetRenderDrawColor(rc.renderer, r, g, b, a);

      return Roo::Constant::NIL;
    }

    /* WithClipRectForm - with-clip-rect */
    SPECIAL_FORM_IMPL(WithClipRectForm,
                      SIG((FN_ARGS((&HostType::RECT),
                                   (Roo::VARARG, &Roo::Type::ANY, NO_EVAL)),
                           EXEC_DISPATCH(&WithClipRectForm::execnode_with_clip_rect))))

    SFORM_LOWER_IMPL(WithClipRectForm)
    {
      auto& elements = ast_node->get_children();
      if (elements.size() < 2)
      {
        throw Roo::RooException("Invalid with-clip-rect form: " + ast_node->to_string());
      }

      Roo::uptr_exec_node_v exec_nodes;
      exec_nodes.reserve(elements.size() - 1);
      for (size_t i = 1; i < elements.size(); i++)
      {
        exec_nodes.push_back(Roo::lower_expr(ctx, elements[i]));
      }

      return std::make_unique<Roo::ExecNode>(
        Roo::SpecialFormNode(this, Roo::sptr_val_v{}, std::move(exec_nodes)));
    }

    EXECNODE_BODY(WithClipRectForm, execnode_with_clip_rect)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      if (snode.exec_nodes.empty())
      {
        throw Roo::InvocationException("Invalid with-clip-rect execution node.");
      }

      Roo::sptr_val clip_value = Roo::exec(ctx, *snode.exec_nodes.front());
      if (!HostType::RECT.is_type_of(*clip_value))
      {
        auto coercion = HostType::RECT.coerce(ctx, clip_value);
        if (!coercion.success)
        {
          throw Roo::TypeError("with-clip-rect: clip rect must be a Rect or rect map.");
        }
        clip_value = coercion.result;
      }

      const Rect requested_clip = Roo::obj<Rect>(*clip_value);
      std::optional<Rect> previous_clip = rc.current_clip_rect;
      rc.set_clip_rect(intersect_clip_rect(previous_clip, requested_clip));

      Roo::sptr_val result = Roo::Constant::NIL;
      try
      {
        for (size_t i = 1; i < snode.exec_nodes.size(); i++)
        {
          result = Roo::exec(ctx, *snode.exec_nodes[i]);
        }
      }
      catch (...)
      {
        rc.set_clip_rect(previous_clip);
        throw;
      }

      rc.set_clip_rect(previous_clip);
      return result;
    }

  } // namespace Function

  RenderNamespace::RenderNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__RENDER))
  {
    values.emplace(FN__ONTO_IMAGE_BANG, Function::RenderOntoImageBang::make());
    values.emplace(FN__DRAW_IMAGE_BANG, Function::DrawImageBang::make());
    values.emplace(FN__PROJECT_IMAGE_BANG, Function::ProjectImageBang::make());
    values.emplace(FN__PROJECT_POINT, Function::ProjectPoint::make());
    values.emplace(FN__DRAW_IMAGES_BANG, Function::DrawImagesBang::make());
    values.emplace(FN__DRAW_CIRCLE_BANG, Function::DrawCircleBang::make());
    values.emplace(FN__DRAW_ELLIPSE_BANG, Function::DrawEllipseBang::make());
    values.emplace(FN__DRAW_LINE_BANG, Function::DrawLineBang::make());
    values.emplace(FN__DRAW_POLYGON_BANG, Function::DrawPolygonBang::make());
    values.emplace(FN__DRAW_RECT_BANG, Function::DrawRectBang::make());
    values.emplace(FN__RENDER_TEXT_BANG, Function::RenderTextBang::make());
    values.emplace(FN__TEXT_METRICS, Function::TextMetrics::make());
    values.emplace(FN__TEXT_SIZE, Function::TextSize::make());
    values.emplace(FN__USE_COLOR_BANG, Function::UseColorBang::make());
    values.emplace(FN__WITH_CLIP_RECT, Function::WithClipRectForm::make());
  }
} // namespace Pixils::Script
