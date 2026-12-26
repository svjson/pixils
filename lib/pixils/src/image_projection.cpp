#include <pixils/context.h>
#include <pixils/image_projection.h>

#include <SDL3/SDL_error.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace Pixils
{
  namespace
  {
    struct Sample
    {
      Point3 point;
      SDL_FPoint uv;
    };

    Point3 rotate_x(Point3 point, float angle)
    {
      const float c = std::cos(angle);
      const float s = std::sin(angle);
      return {point.x, (c * point.y) - (s * point.z), (s * point.y) + (c * point.z)};
    }

    Point3 rotate_y(Point3 point, float angle)
    {
      const float c = std::cos(angle);
      const float s = std::sin(angle);
      return {(c * point.x) + (s * point.z), point.y, (-s * point.x) + (c * point.z)};
    }

    Point3 rotate_z(Point3 point, float angle)
    {
      const float c = std::cos(angle);
      const float s = std::sin(angle);
      return {(c * point.x) - (s * point.y), (s * point.x) + (c * point.y), point.z};
    }

    Point3 into_camera(Point3 point, const ProjectionCamera& camera)
    {
      point = {point.x - camera.position.x,
               point.y - camera.position.y,
               point.z - camera.position.z};
      point = rotate_z(point, -camera.orientation.z);
      point = rotate_y(point, -camera.orientation.y);
      return rotate_x(point, -camera.orientation.x);
    }

    Sample sample(const ImageProjection& projection, float u, float v)
    {
      const auto& plane = projection.plane;
      Point3 point{(u * plane.width) - plane.pivot.x, (v * plane.height) - plane.pivot.y, 0};
      point = rotate_x(point, plane.rotation.x);
      point = rotate_y(point, plane.rotation.y);
      point = rotate_z(point, plane.rotation.z);
      point.x += plane.position.x;
      point.y += plane.position.y;
      point.z += plane.position.z;

      return {
        into_camera(point, projection.camera),
        {(projection.source.x + (u * projection.source.w)) / projection.texture_width,
         (projection.source.y + (v * projection.source.h)) / projection.texture_height}};
    }

    Sample interpolate(const Sample& origin,
                       const Sample& horizontal,
                       const Sample& vertical,
                       float u,
                       float v)
    {
      return {{origin.point.x + (u * (horizontal.point.x - origin.point.x)) +
                 (v * (vertical.point.x - origin.point.x)),
               origin.point.y + (u * (horizontal.point.y - origin.point.y)) +
                 (v * (vertical.point.y - origin.point.y)),
               origin.point.z + (u * (horizontal.point.z - origin.point.z)) +
                 (v * (vertical.point.z - origin.point.z))},
              {origin.uv.x + (u * (horizontal.uv.x - origin.uv.x)) +
                 (v * (vertical.uv.x - origin.uv.x)),
               origin.uv.y + (u * (horizontal.uv.y - origin.uv.y)) +
                 (v * (vertical.uv.y - origin.uv.y))}};
    }

    Point screen_point(Point3 point, const ProjectionCamera& camera)
    {
      return {camera.center.x + (camera.focal_length * point.x / point.z),
              camera.center.y + (camera.focal_length * point.y / point.z)};
    }

    SDL_Vertex vertex(const Sample& sample, const ProjectionCamera& camera)
    {
      const Point screen = screen_point(sample.point, camera);
      return {{screen.x, screen.y}, {1, 1, 1, 1}, sample.uv};
    }

    Sample between(const Sample& a, const Sample& b, float near_plane)
    {
      const float t = (near_plane - a.point.z) / (b.point.z - a.point.z);
      return {{a.point.x + (t * (b.point.x - a.point.x)),
               a.point.y + (t * (b.point.y - a.point.y)),
               near_plane},
              {a.uv.x + (t * (b.uv.x - a.uv.x)), a.uv.y + (t * (b.uv.y - a.uv.y))}};
    }

    void add_triangle(ProjectedImage& mesh,
                      const std::vector<Sample>& samples,
                      std::array<int, 3> triangle,
                      const ProjectionCamera& camera)
    {
      const bool a = samples[triangle[0]].point.z >= camera.near_plane;
      const bool b = samples[triangle[1]].point.z >= camera.near_plane;
      const bool c = samples[triangle[2]].point.z >= camera.near_plane;
      if (a && b && c)
      {
        mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
        return;
      }
      if (!a && !b && !c) return;

      std::array<Sample, 3> corners{samples[triangle[0]],
                                    samples[triangle[1]],
                                    samples[triangle[2]]};
      std::vector<Sample> clipped;
      clipped.reserve(4);
      for (int i = 0; i < 3; ++i)
      {
        const Sample& start = corners[i];
        const Sample& end = corners[(i + 1) % 3];
        const bool start_inside = start.point.z >= camera.near_plane;
        const bool end_inside = end.point.z >= camera.near_plane;
        if (start_inside) clipped.push_back(start);
        if (start_inside != end_inside)
          clipped.push_back(between(start, end, camera.near_plane));
      }

      const int first = static_cast<int>(mesh.vertices.size());
      for (const Sample& corner : clipped)
        mesh.vertices.push_back(vertex(corner, camera));
      for (int i = 1; i + 1 < static_cast<int>(clipped.size()); ++i)
        mesh.indices.insert(mesh.indices.end(), {first, first + i, first + i + 1});
    }

    struct SamplingGuard
    {
      SDL_Texture* texture;
      std::optional<SDL_ScaleMode> previous;

      SamplingGuard(SDL_Texture* texture, std::optional<SDL_ScaleMode> sampling)
        : texture(texture)
      {
        if (sampling)
        {
          SDL_ScaleMode current;
          if (!SDL_GetTextureScaleMode(texture, &current) ||
              !SDL_SetTextureScaleMode(texture, *sampling))
            throw std::runtime_error("Failed to set projected image sampling");
          previous = current;
        }
      }

      ~SamplingGuard()
      {
        if (previous) SDL_SetTextureScaleMode(texture, *previous);
      }
    };
  } // namespace

  std::optional<Point> project_point(Point point,
                                     const ImagePlane& plane,
                                     const ProjectionCamera& camera)
  {
    if (!(camera.focal_length > 0 && camera.near_plane > 0))
      throw std::invalid_argument("Projection camera distances must be positive");
    Point3 world{point.x - plane.pivot.x, point.y - plane.pivot.y, 0};
    world = rotate_x(world, plane.rotation.x);
    world = rotate_y(world, plane.rotation.y);
    world = rotate_z(world, plane.rotation.z);
    world.x += plane.position.x;
    world.y += plane.position.y;
    world.z += plane.position.z;
    const Point3 viewed = into_camera(world, camera);
    if (viewed.z < camera.near_plane) return std::nullopt;
    return screen_point(viewed, camera);
  }

  ProjectedImage project_image(const ImageProjection& projection)
  {
    const auto& plane = projection.plane;
    const auto& camera = projection.camera;
    if (!(plane.width > 0 && plane.height > 0 && projection.cell_size > 0 &&
          camera.focal_length > 0 && camera.near_plane > 0 && projection.texture_width > 0 &&
          projection.texture_height > 0))
      throw std::invalid_argument("Image projection dimensions must be positive");

    const Sample top_left = sample(projection, 0, 0);
    const Sample top_right = sample(projection, 1, 0);
    const Sample bottom_left = sample(projection, 0, 1);
    const bool constant_depth = std::abs(top_left.point.z - top_right.point.z) < 0.0001f &&
                                std::abs(top_left.point.z - bottom_left.point.z) < 0.0001f;
    const double columns_count =
      constant_depth ? 1
                     : std::ceil(static_cast<double>(plane.width) / projection.cell_size);
    const double rows_count =
      constant_depth ? 1
                     : std::ceil(static_cast<double>(plane.height) / projection.cell_size);
    if (columns_count * rows_count > 65536)
      throw std::invalid_argument("Image projection exceeds 65536 mesh cells");
    const int columns = static_cast<int>(columns_count);
    const int rows = static_cast<int>(rows_count);

    ProjectedImage mesh;
    std::vector<Sample> samples;
    samples.reserve(static_cast<size_t>(columns + 1) * (rows + 1));
    mesh.vertices.reserve(static_cast<size_t>(columns + 1) * (rows + 1));
    mesh.indices.reserve(static_cast<size_t>(columns) * rows * 6);
    for (int row = 0; row <= rows; ++row)
      for (int column = 0; column <= columns; ++column)
      {
        Sample point = interpolate(top_left,
                                   top_right,
                                   bottom_left,
                                   static_cast<float>(column) / columns,
                                   static_cast<float>(row) / rows);
        samples.push_back(point);
        mesh.vertices.push_back(point.point.z >= camera.near_plane ? vertex(point, camera)
                                                                   : SDL_Vertex{});
      }

    for (int row = 0; row < rows; ++row)
      for (int column = 0; column < columns; ++column)
      {
        const int upper_left = (row * (columns + 1)) + column;
        const int upper_right = upper_left + 1;
        const int lower_left = upper_left + columns + 1;
        const int lower_right = lower_left + 1;
        add_triangle(mesh, samples, {upper_left, upper_right, lower_right}, camera);
        add_triangle(mesh, samples, {upper_left, lower_right, lower_left}, camera);
      }
    return mesh;
  }

  void render_projected_image(RenderContext& context,
                              SDL_Texture* texture,
                              const ImageProjection& projection,
                              std::optional<SDL_ScaleMode> sampling)
  {
    if (texture == context.current_render_target)
      throw std::invalid_argument("Cannot project an image onto itself");
    ProjectedImage mesh = project_image(projection);
    if (mesh.indices.empty()) return;
    SamplingGuard guard(texture, sampling);
    if (!SDL_RenderGeometryRaw(context.renderer,
                               texture,
                               &mesh.vertices[0].position.x,
                               sizeof(SDL_Vertex),
                               &mesh.vertices[0].color,
                               sizeof(SDL_Vertex),
                               &mesh.vertices[0].tex_coord.x,
                               sizeof(SDL_Vertex),
                               static_cast<int>(mesh.vertices.size()),
                               mesh.indices.data(),
                               static_cast<int>(mesh.indices.size()),
                               sizeof(int)))
      throw std::runtime_error(SDL_GetError());
  }
} // namespace Pixils
