#include "../fixture.h"
#include <pixils/program.h>

#include <gtest/gtest.h>
#include <roo/host/object.h>

using DefProgramTest = BaseFixture;

TEST_F(DefProgramTest, omitted_vsync_is_unspecified)
{
  runtime.eval("(pixils/defprogram app {})");

  auto program_val = runtime.eval("(get pixils/programs 'app)");
  Pixils::Program& program = Roo::obj<Pixils::Program>(*program_val);
  EXPECT_FALSE(program.vsync.has_value());
}

TEST_F(DefProgramTest, vsync_accepts_true_and_false)
{
  runtime.eval(R"(
    (pixils/defprogram enabled {:vsync true
                                :target-frame-rate 60})
    (pixils/defprogram disabled {:vsync false})
  )");

  auto enabled_val = runtime.eval("(get pixils/programs 'enabled)");
  auto disabled_val = runtime.eval("(get pixils/programs 'disabled)");
  Pixils::Program& enabled = Roo::obj<Pixils::Program>(*enabled_val);
  Pixils::Program& disabled = Roo::obj<Pixils::Program>(*disabled_val);
  ASSERT_TRUE(enabled.vsync.has_value());
  ASSERT_TRUE(disabled.vsync.has_value());
  EXPECT_TRUE(*enabled.vsync);
  EXPECT_FALSE(*disabled.vsync);
  EXPECT_EQ(enabled.target_frame_rate, 60);
}

TEST_F(DefProgramTest, vsync_rejects_non_boolean)
{
  EXPECT_THROW(runtime.eval("(pixils/defprogram app {:vsync :on})"), Roo::TypeError);
}
