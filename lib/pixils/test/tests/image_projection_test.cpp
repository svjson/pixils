#include <pixils/image_projection.h>

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>

namespace
{
  Pixils::ImageProjection projection()
  {
    Pixils::ImageProjection value;
    value.source = {0, 0, 64, 32};
    value.texture_width = 64;
    value.texture_height = 32;
    value.plane.width = 64;
    value.plane.height = 32;
    value.camera.position = {32, 16, -100};
    value.camera.center = {32, 16};
    value.camera.focal_length = 100;
    return value;
  }
} // namespace

TEST(ImageProjectionTest, parallel_plane_uses_two_triangles_at_native_size)
{
  auto mesh = Pixils::project_image(projection());

  ASSERT_EQ(mesh.vertices.size(), 4u);
  ASSERT_EQ(mesh.indices.size(), 6u);
  EXPECT_FLOAT_EQ(mesh.vertices[0].position.x, 0);
  EXPECT_FLOAT_EQ(mesh.vertices[0].position.y, 0);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.x, 64);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.y, 32);
  EXPECT_FLOAT_EQ(mesh.vertices[3].tex_coord.x, 1);
  EXPECT_FLOAT_EQ(mesh.vertices[3].tex_coord.y, 1);
}

TEST(ImageProjectionTest, deeper_plane_shrinks_toward_camera_center)
{
  auto input = projection();
  input.plane.position.z = 100;

  auto mesh = Pixils::project_image(input);

  EXPECT_FLOAT_EQ(mesh.vertices[0].position.x, 16);
  EXPECT_FLOAT_EQ(mesh.vertices[0].position.y, 8);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.x, 48);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.y, 24);
}

TEST(ImageProjectionTest, point_projection_matches_the_drawn_plane)
{
  auto input = projection();
  input.plane.position = {200, 100, 100};
  input.plane.pivot = {20, 10};
  auto mesh = Pixils::project_image(input);
  auto screen = Pixils::project_point({0, 0}, input.plane, input.camera);

  ASSERT_TRUE(screen.has_value());
  EXPECT_FLOAT_EQ(screen->x, mesh.vertices[0].position.x);
  EXPECT_FLOAT_EQ(screen->y, mesh.vertices[0].position.y);
}

TEST(ImageProjectionTest, point_projection_respects_rotation_and_near_plane)
{
  auto input = projection();
  input.plane.rotation.y = 0.25f;
  input.cell_size = 64;
  auto mesh = Pixils::project_image(input);
  auto screen = Pixils::project_point({64, 0}, input.plane, input.camera);

  ASSERT_TRUE(screen.has_value());
  EXPECT_FLOAT_EQ(screen->x, mesh.vertices[1].position.x);
  EXPECT_FLOAT_EQ(screen->y, mesh.vertices[1].position.y);

  input.camera.position.z = 10;
  EXPECT_FALSE(Pixils::project_point({64, 0}, input.plane, input.camera));
}

TEST(ImageProjectionTest, pivot_locates_the_plane_in_world_space)
{
  auto input = projection();
  input.plane.position = {32, 16, 0};
  input.plane.pivot = {32, 16};

  auto mesh = Pixils::project_image(input);

  EXPECT_FLOAT_EQ(mesh.vertices[0].position.x, 0);
  EXPECT_FLOAT_EQ(mesh.vertices[0].position.y, 0);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.x, 64);
  EXPECT_FLOAT_EQ(mesh.vertices[3].position.y, 32);
}

TEST(ImageProjectionTest, cell_size_controls_tessellation)
{
  auto input = projection();
  input.plane.rotation.y = 0.25f;
  input.cell_size = 16;
  auto fine = Pixils::project_image(input);
  input.cell_size = 32;
  auto coarse = Pixils::project_image(input);

  EXPECT_EQ(fine.indices.size(), 48u);
  EXPECT_EQ(coarse.indices.size(), 12u);
}

TEST(ImageProjectionTest, source_crop_maps_to_cropped_texture_coordinates)
{
  auto input = projection();
  input.source = {16, 8, 32, 16};
  input.plane.width = 32;
  input.plane.height = 16;

  auto mesh = Pixils::project_image(input);

  ASSERT_EQ(mesh.vertices.size(), 4u);
  EXPECT_FLOAT_EQ(mesh.vertices[0].tex_coord.x, 0.25f);
  EXPECT_FLOAT_EQ(mesh.vertices[0].tex_coord.y, 0.25f);
  EXPECT_FLOAT_EQ(mesh.vertices[3].tex_coord.x, 0.75f);
  EXPECT_FLOAT_EQ(mesh.vertices[3].tex_coord.y, 0.75f);
}

TEST(ImageProjectionTest, rotated_plane_subdivides_and_clips_at_near_plane)
{
  auto input = projection();
  input.camera.position = {0, 0, -16};
  input.plane.position = {0, 0, 0};
  input.plane.pivot = {32, 0};
  input.plane.rotation.y = std::numbers::pi_v<float> / 2;

  auto mesh = Pixils::project_image(input);

  ASSERT_FALSE(mesh.indices.empty());
  EXPECT_GT(mesh.vertices.size(), 4u);
  for (int index : mesh.indices)
  {
    const auto& vertex = mesh.vertices[index];
    EXPECT_TRUE(std::isfinite(vertex.position.x));
    EXPECT_TRUE(std::isfinite(vertex.position.y));
    EXPECT_GE(vertex.tex_coord.x, 0);
    EXPECT_LE(vertex.tex_coord.x, 1);
  }
}

TEST(ImageProjectionTest, plane_behind_camera_draws_nothing)
{
  auto input = projection();
  input.camera.position.z = 10;

  auto mesh = Pixils::project_image(input);

  EXPECT_TRUE(mesh.indices.empty());
}

TEST(ImageProjectionTest, camera_orientation_changes_projection)
{
  auto input = projection();
  input.camera.orientation.y = 0.1f;

  auto mesh = Pixils::project_image(input);

  ASSERT_FALSE(mesh.indices.empty());
  EXPECT_NE(mesh.vertices[0].position.x, 0);
}
