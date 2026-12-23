#include "../fixture.h"
#include <pixils/program.h>

#include <gtest/gtest.h>
#include <roo/host/object.h>

using DefProgramTest = BaseFixture;

TEST_F(DefProgramTest, frame_wait_defaults_to_precise)
{
  runtime.eval("(pixils/defprogram app {})");

  auto program_val = runtime.eval("(get pixils/programs 'app)");
  Pixils::Program& program = Roo::obj<Pixils::Program>(*program_val);
  EXPECT_EQ(program.frame_wait, Pixils::Program::FrameWait::PRECISE);
  EXPECT_EQ(runtime.eval("(get-in (get pixils/programs 'app) [:frame-wait])")->to_string(),
            ":precise");
}

TEST_F(DefProgramTest, frame_wait_accepts_precise_and_spin)
{
  runtime.eval(R"(
    (pixils/defprogram precise {:frame-wait :precise})
    (pixils/defprogram spin {:frame-wait :spin})
  )");

  auto precise_val = runtime.eval("(get pixils/programs 'precise)");
  auto spin_val = runtime.eval("(get pixils/programs 'spin)");
  Pixils::Program& precise = Roo::obj<Pixils::Program>(*precise_val);
  Pixils::Program& spin = Roo::obj<Pixils::Program>(*spin_val);
  EXPECT_EQ(precise.frame_wait, Pixils::Program::FrameWait::PRECISE);
  EXPECT_EQ(spin.frame_wait, Pixils::Program::FrameWait::SPIN);
  EXPECT_EQ(runtime.eval("(get-in (get pixils/programs 'spin) [:frame-wait])")->to_string(),
            ":spin");
}

TEST_F(DefProgramTest, frame_wait_rejects_unknown_keyword_and_wrong_type)
{
  EXPECT_THROW(runtime.eval("(pixils/defprogram app {:frame-wait :sleep})"), Roo::TypeError);
  EXPECT_THROW(runtime.eval("(pixils/defprogram app {:frame-wait \"spin\"})"),
               Roo::TypeError);
}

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

TEST_F(DefProgramTest, virtual_gamepad_is_opt_in)
{
  runtime.eval(R"(
    (pixils/defprogram default {})
    (pixils/defprogram enabled {:virtual-gamepad {:enabled true
                                                 :disable-when-controller-connected true}})
    (pixils/defprogram disabled {:virtual-gamepad {:enabled false}})
  )");

  auto program = [this](const char* name) -> Pixils::Program&
  {
    return Roo::obj<Pixils::Program>(
      *runtime.eval(std::string("(get pixils/programs '") + name + ")"));
  };
  EXPECT_FALSE(program("default").virtual_gamepad.enabled);
  EXPECT_TRUE(program("enabled").virtual_gamepad.enabled);
  EXPECT_TRUE(program("enabled").virtual_gamepad.disable_when_controller_connected);
  EXPECT_FALSE(program("disabled").virtual_gamepad.enabled);
  EXPECT_FALSE(program("disabled").virtual_gamepad.disable_when_controller_connected);
  EXPECT_THROW(runtime.eval("(pixils/defprogram invalid {:virtual-gamepad :on})"),
               Roo::TypeError);
  EXPECT_THROW(runtime.eval("(pixils/defprogram invalid {:virtual-gamepad true})"),
               Roo::TypeError);
}

TEST_F(DefProgramTest, virtual_gamepad_config_can_be_replaced_at_runtime)
{
  runtime.eval("(pixils/defprogram app {:virtual-gamepad {:enabled true}})");
  auto program_val = runtime.eval("(get pixils/programs 'app)");
  Pixils::Program& program = Roo::obj<Pixils::Program>(*program_val);

  runtime.eval(R"(
    (assoc! (get pixils/programs 'app) :virtual-gamepad
            {:enabled true :disable-when-controller-connected true})
  )");
  EXPECT_TRUE(program.virtual_gamepad.enabled);
  EXPECT_TRUE(program.virtual_gamepad.disable_when_controller_connected);
  EXPECT_EQ(runtime.eval("(get-in (get pixils/programs 'app) [:virtual-gamepad :enabled])")
              ->to_string(),
            "true");

  runtime.eval("(assoc! (get pixils/programs 'app) :virtual-gamepad {:enabled false})");
  EXPECT_FALSE(program.virtual_gamepad.enabled);
  EXPECT_FALSE(program.virtual_gamepad.disable_when_controller_connected);
  EXPECT_THROW(
    runtime.eval("(assoc! (get pixils/programs 'app) :virtual-gamepad {:enabled :on})"),
    Roo::TypeError);
  EXPECT_FALSE(program.virtual_gamepad.enabled);
}
