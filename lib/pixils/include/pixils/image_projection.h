#ifndef PIXILS_IMAGE_PROJECTION_H
#define PIXILS_IMAGE_PROJECTION_H

#include <pixils/geom.h>

#include <SDL3/SDL_render.h>
#include <optional>
#include <vector>

namespace Pixils
{
  struct RenderContext;

  struct Point3
  {
    float x = 0;
    float y = 0;
    float z = 0;
  };

  struct ImagePlane
  {
    Point3 position;
    Point3 rotation;
    Point pivot;
    float width = 0;
    float height = 0;
  };

  struct ProjectionCamera
  {
    Point3 position;
    Point3 orientation;
    Point center;
    float focal_length = 0;
    float near_plane = 1;
  };

  struct ImageProjection
  {
    SDL_FRect source;
    int texture_width = 0;
    int texture_height = 0;
    ImagePlane plane;
    ProjectionCamera camera;
    float cell_size = 16;
  };

  struct ProjectedImage
  {
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
  };

  /**
   * Project a textured plane into screen-space triangles.
   *
   * Args:
   *   projection: Image crop, plane pose, camera, and mesh density.
   * Returns:
   *   Indexed vertices for visible geometry, or an empty index list.
   */
  ProjectedImage project_image(const ImageProjection& projection);

  /**
   * Project a point in a plane's local coordinates into screen space.
   *
   * Args:
   *   point: Local point before the plane pivot and rotation.
   *   plane: World placement and rotation of the point's plane.
   *   camera: View pose and perspective settings.
   * Returns:
   *   Screen point, or nothing behind the near plane.
   */
  std::optional<Point> project_point(Point point,
                                     const ImagePlane& plane,
                                     const ProjectionCamera& camera);

  /**
   * Draw a projected image on the current render target.
   *
   * Args:
   *   context: Active render context.
   *   texture: Borrowed image texture, distinct from the current target.
   *   projection: Image crop, plane pose, camera, and mesh density.
   *   sampling: Temporary texture sampling mode, or the existing setting.
   * Returns:
   *   Nothing.
   */
  void render_projected_image(RenderContext& context,
                              SDL_Texture* texture,
                              const ImageProjection& projection,
                              std::optional<SDL_ScaleMode> sampling = std::nullopt);
} // namespace Pixils

#endif
