#include <pixils/context.h>
#include <pixils/script.h>

#include <gtest/gtest.h>
#include <roo/runtime/seq.h>

TEST(PixilsRuntimeArgumentsTest, exposes_exact_launch_arguments_before_application_load)
{
  Pixils::RenderContext context;
  auto runtime = Pixils::init_roo_runtime(
    context,
    "test",
    [](Pixils::RuntimeConfiguration* config)
    {
      config->arguments = {"--game", "levels/level one.edn", "quote\"value"};
    },
    {});

  auto arguments = runtime.lookup("pixils/arguments");
  ASSERT_NE(arguments, nullptr);
  auto entries = Roo::get_children(*arguments);
  ASSERT_EQ(entries.size(), 3u);
  EXPECT_EQ(entries[0]->str(), "--game");
  EXPECT_EQ(entries[1]->str(), "levels/level one.edn");
  EXPECT_EQ(entries[2]->str(), "quote\"value");
}

TEST(PixilsRuntimeArgumentsTest, defaults_to_an_empty_vector)
{
  Pixils::RenderContext context;
  auto runtime = Pixils::init_roo_runtime(context, "test", {});
  auto arguments = runtime.lookup("pixils/arguments");
  ASSERT_NE(arguments, nullptr);
  EXPECT_TRUE(Roo::get_children(*arguments).empty());
}
