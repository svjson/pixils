#include <pixils/image_render.h>

#include <gtest/gtest.h>

TEST(ImageRenderTest, mask_alpha_keeps_fractional_coverage)
{
  EXPECT_EQ(Pixils::masked_alpha(200, 255, Pixils::ImageMaskPolarity::KEEP), 200);
  EXPECT_EQ(Pixils::masked_alpha(200, 0, Pixils::ImageMaskPolarity::KEEP), 0);
  EXPECT_EQ(Pixils::masked_alpha(200, 128, Pixils::ImageMaskPolarity::KEEP), 100);
}

TEST(ImageRenderTest, mask_alpha_removes_fractional_coverage)
{
  EXPECT_EQ(Pixils::masked_alpha(200, 0, Pixils::ImageMaskPolarity::REMOVE), 200);
  EXPECT_EQ(Pixils::masked_alpha(200, 255, Pixils::ImageMaskPolarity::REMOVE), 0);
  EXPECT_EQ(Pixils::masked_alpha(200, 128, Pixils::ImageMaskPolarity::REMOVE), 100);
}
