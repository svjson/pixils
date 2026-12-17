#include "render_fixture.h"
#include <pixils/asset/embedded_assets.h>
#include <pixils/font_registry.h>

#include <array>
#include <gtest/gtest.h>
#include <roo/io/embedded_file_system.h>

using FontRegistryTest = RenderFixture;

TEST_F(FontRegistryTest, loads_ttf_from_configured_file_system)
{
  const auto& ttf = Pixils::Assets::autoega_8x14_ttf;
  const std::array<Roo::EmbeddedFile, 1> files{
    {{"assets/font.ttf", {reinterpret_cast<const char*>(ttf.data), ttf.size}}}};
  Roo::EmbeddedFileSystem fs(files);

  EXPECT_TRUE(render_ctx.font_registry->register_ttf_font("test/font",
                                                          render_ctx.renderer,
                                                          fs,
                                                          "assets/font.ttf",
                                                          14));
  EXPECT_TRUE(render_ctx.font_registry->has_font("test/font"));
}
