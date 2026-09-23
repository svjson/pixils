#include <pixils/binding/pixils_namespace.h>
#include <pixils/runtime/view.h>

#include <gtest/gtest.h>
#include <roo/lang/func.h>
#include <roo/lang/num.h>
#include <roo/runtime/dict.h>
#include <vector>

TEST(ViewAdapterGettersTest, exposes_lifetime_safe_definition_values)
{
  Roo::sptr_val classes;
  Roo::sptr_val action_map;
  Roo::sptr_val update;
  Roo::sptr_val on_key_down;
  Roo::sptr_val on_key_up;
  Roo::sptr_val on_double_click;
  auto source_payload = Roo::map({Roo::keyword("source"), Roo::keyword("keyboard")});
  const Roo::Value* update_address = nullptr;
  const Roo::Value* key_down_address = nullptr;
  const Roo::Value* key_up_address = nullptr;
  const Roo::Value* double_click_address = nullptr;

  {
    Pixils::Runtime::ViewDefinition definition;
    definition.class_names = {"ui/control", "ui/primary"};
    definition.action_map = Roo::map({Roo::keyword("key/f2"),
                                      Roo::map({Roo::keyword("action"),
                                                Roo::keyword("game/new-game"),
                                                Roo::keyword("payload"),
                                                source_payload})});
    definition.update = Roo::IdentityFunction::make();
    definition.on_key_down = Roo::IncFunction::make();
    definition.on_key_up = Roo::DecFunction::make();
    definition.on_double_click = Roo::IdentityFunction::make();
    update_address = definition.update.get();
    key_down_address = definition.on_key_down.get();
    key_up_address = definition.on_key_up.get();
    double_click_address = definition.on_double_click.get();

    auto view = std::make_shared<Pixils::Runtime::View>();
    view->definition = &definition;
    auto adapter = Pixils::Script::ViewAdapter::wrap(view);

    classes = Roo::Dict::get_property(adapter, Roo::keyword("class"));
    action_map = Roo::Dict::get_property(adapter, Roo::keyword("action-map"));
    update = Roo::Dict::get_property(adapter, Roo::keyword("update"));
    on_key_down = Roo::Dict::get_property(adapter, Roo::keyword("on-key-down"));
    on_key_up = Roo::Dict::get_property(adapter, Roo::keyword("on-key-up"));
    on_double_click = Roo::Dict::get_property(adapter, Roo::keyword("on-double-click"));

    EXPECT_NE(action_map, definition.action_map);
  }

  EXPECT_EQ(classes->to_string(), "[:ui/control :ui/primary]");
  EXPECT_EQ(update.get(), update_address);
  EXPECT_EQ(on_key_down.get(), key_down_address);
  EXPECT_EQ(on_key_up.get(), key_up_address);
  EXPECT_EQ(on_double_click.get(), double_click_address);

  auto binding = Roo::Dict::get_property(action_map, Roo::keyword("key/f2"));
  auto payload = Roo::Dict::get_property(binding, Roo::keyword("payload"));
  ASSERT_NE(payload, source_payload);
  Roo::Dict::set_property(payload, Roo::keyword("source"), Roo::keyword("mouse"));

  EXPECT_EQ(Roo::Dict::get_property(source_payload, Roo::keyword("source"))->to_string(),
            ":keyboard");
}

TEST(ViewAdapterGettersTest, exposes_render_and_remaining_keyboard_and_mouse_hooks)
{
  std::vector<Roo::sptr_val> exposed_hooks;
  Roo::sptr_val on_key_held;
  auto source_held = Roo::map({Roo::keyword("key/space"), Roo::IncFunction::make()});
  const Roo::Value* hook_address = nullptr;

  {
    Pixils::Runtime::ViewDefinition definition;
    auto hook = Roo::IdentityFunction::make();
    hook_address = hook.get();
    definition.render = hook;
    definition.on_key_held = source_held;
    definition.on_mouse_down = hook;
    definition.on_mouse_up = hook;
    definition.on_click = hook;
    definition.on_mouse_enter = hook;
    definition.on_mouse_leave = hook;
    definition.on_mouse_motion = hook;
    definition.on_mouse_wheel = hook;

    auto view = std::make_shared<Pixils::Runtime::View>();
    view->definition = &definition;
    auto adapter = Pixils::Script::ViewAdapter::wrap(view);

    for (const char* property : {"render",
                                 "on-mouse-down",
                                 "on-mouse-up",
                                 "on-click",
                                 "on-mouse-enter",
                                 "on-mouse-leave",
                                 "on-mouse-motion",
                                 "on-mouse-wheel"})
    {
      exposed_hooks.push_back(Roo::Dict::get_property(adapter, Roo::keyword(property)));
    }
    on_key_held = Roo::Dict::get_property(adapter, Roo::keyword("on-key-held"));

    EXPECT_NE(on_key_held, source_held);
  }

  for (const auto& hook : exposed_hooks)
  {
    EXPECT_EQ(hook.get(), hook_address);
  }
  EXPECT_EQ(Roo::Dict::get_property(on_key_held, Roo::keyword("key/space")),
            Roo::Dict::get_property(source_held, Roo::keyword("key/space")));

  Roo::Dict::set_property(on_key_held, Roo::keyword("key/space"), Roo::DecFunction::make());
  EXPECT_NE(Roo::Dict::get_property(on_key_held, Roo::keyword("key/space")),
            Roo::Dict::get_property(source_held, Roo::keyword("key/space")));
}
