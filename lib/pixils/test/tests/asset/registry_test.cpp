#include "../render_fixture.h"

#include <pixils/asset/registry.h>
#include <pixils/asset/embedded_assets.h>
#include <roo/io/embedded_file_system.h>

#include <array>

#include <gtest/gtest.h>
#include <sdl3_mock/mock_resources.h>

class AssetRegistryTest : public RenderFixture
{
};

TEST_F(AssetRegistryTest, loads_image_from_configured_file_system)
{
  const auto& png = Pixils::Assets::consolefont_png;
  const std::array<Roo::EmbeddedFile, 1> files{{
    {"assets/font.png", {reinterpret_cast<const char*>(png.data), png.size}}}};
  Roo::EmbeddedFileSystem fs(files);
  Pixils::Asset::Registry assets(render_ctx, "src", &fs);
  Pixils::Runtime::ResourceDependencies deps;
  deps.images.push_back({"font", "../assets/font.png"});

  assets.declare_bundle("test", deps);
  ASSERT_NE(assets.get_image_surface("test", "font"), nullptr);
}

TEST_F(AssetRegistryTest, alpha_mask_reuses_texture_after_generated_image_changes)
{
  runtime.eval(R"(
    (pixils.resource/create-bundle! :generated)
    (pixils.resource/create-image!
      :generated/sprite
      {:size {:w 8 :h 8}
       :readback? false}
      (fn [] (pixils.render/rect! {:x 1 :y 1 :w 4 :h 4}
                                  {:fill true
                                   :color "#ff000080"})))
  )");

  ASSERT_EQ(render_ctx.asset_registry->get_image_surface("generated", "sprite"), nullptr);
  SDL_Texture* source = render_ctx.asset_registry->get_image("generated", "sprite");
  SDL_Texture* mask = render_ctx.asset_registry->get_alpha_mask(render_ctx,
                                                               "generated",
                                                               "sprite");
  ASSERT_NE(mask, nullptr);
  EXPECT_NE(mask, source);
  EXPECT_EQ(mask->scale_mode, SDL_SCALEMODE_NEAREST);
  ASSERT_EQ(mask->render_ops.size(), 2u);
  EXPECT_EQ(mask->render_ops[0].type, RenderOpType::RENDER_COPY);
  EXPECT_EQ(mask->render_ops[0].rendered_texture, source);
  EXPECT_EQ(mask->render_ops[1].type, RenderOpType::FILL_RECT);

  const size_t texture_count = SDL3Mock::created_textures.size();
  EXPECT_EQ(render_ctx.asset_registry->get_alpha_mask(render_ctx, "generated", "sprite"),
            mask);
  EXPECT_EQ(SDL3Mock::created_textures.size(), texture_count);
  EXPECT_EQ(mask->render_ops.size(), 2u);

  runtime.eval(R"(
    (pixils.render/onto-image!
      :generated/sprite
      {:readback? false}
      (fn [] (pixils.render/rect! {:x 2 :y 2 :w 3 :h 3}
                                  {:fill true
                                   :color "#0000ff"})))
  )");

  EXPECT_EQ(render_ctx.asset_registry->get_alpha_mask(render_ctx, "generated", "sprite"),
            mask);
  EXPECT_EQ(SDL3Mock::created_textures.size(), texture_count);
  EXPECT_EQ(mask->render_ops.size(), 4u);
  EXPECT_EQ(render_ctx.current_render_target, render_target());
  EXPECT_EQ(render_ctx.asset_registry->get_image_surface("generated", "sprite"), nullptr);
}
