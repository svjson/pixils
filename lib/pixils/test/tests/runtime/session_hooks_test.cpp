
#include "session_fixture.h"

#include <SDL3/SDL_keycode.h>
#include <gtest/gtest.h>
#include <roo/exception.h>
#include <roo/host/object.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

using namespace ::testing;

class SessionHooksTest : public SessionFixture
{
};

TEST_F(SessionHooksTest, push_mode_with_no_hooks_does_not_crash)
{
  // Given
  runtime.eval("(pixils/defmode test-mode {})");

  // Then
  EXPECT_NO_THROW(session.push_mode("test-mode", Roo::Constant::NIL));
}

TEST_F(SessionHooksTest, push_mode_with_no_init_hook_preserves_initial_state)
{
  // Given
  runtime.eval("(pixils/defmode stateless-mode {})");
  auto initial_state = Roo::number(100);

  // When
  session.push_mode("stateless-mode", initial_state);

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(100));
}

TEST_F(SessionHooksTest, update_mode_with_no_update_hook_preserves_state)
{
  // Given
  runtime.eval("(pixils/defmode test-mode {})");
  auto initial_state = Roo::number(42);
  session.push_mode("test-mode", initial_state);

  // When
  session.update_mode();

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(42));
}

TEST_F(SessionHooksTest, update_mode_with_symbol_reference_to_callable_is_invoked)
{
  // Given
  runtime.eval("(defun count-update! [state ctx] 99)");
  runtime.eval("(pixils/defmode counting-mode {:update count-update!})");
  session.push_mode("counting-mode", Roo::number(0));

  // When
  session.update_mode();

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(99));
}

TEST_F(SessionHooksTest, update_mode_with_callable_hook_is_invoked)
{
  // Given
  runtime.eval("(pixils/defmode counting-mode {:update (fn [state ctx] 99)})");
  session.push_mode("counting-mode", Roo::number(0));

  // When
  session.update_mode();

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(99));
}

TEST_F(SessionHooksTest, mutate_view_replaces_update_after_current_hook)
{
  runtime.eval(R"(
    (defun replacement-update [state _ctx]
      (assoc state :version 2))

    (pixils/defmode patchable-mode
      {:init (fn [_state _ctx] {:version 0})
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc draft
                                                    :update
                                                    replacement-update)))
                   (assoc state :version 1)))})
  )");
  auto modes = runtime.lookup(Pixils::Script::ID__PIXILS__MODES);
  auto registered_value = Roo::Dict::get_property(modes, Roo::symbol("patchable-mode"));
  auto& registered_mode = Roo::obj<Pixils::Runtime::Mode>(*registered_value);
  auto registered_update = registered_mode.update;
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();

  ASSERT_NE(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->state->to_string(), "{:version 1}");
  EXPECT_EQ(registered_mode.update, registered_update);
  EXPECT_NE(session.active_mode->definition->update, registered_update);

  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:version 2}");
}

TEST_F(SessionHooksTest, mutate_view_ignores_non_complex_results)
{
  runtime.eval(R"(
    (defun ignored-update [_state _ctx]
      :replaced)

    (pixils/defmode patchable-mode
      {:init (fn [_state _ctx] {:count 0})
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (do
                                               (assoc! draft :update ignored-update)
                                               nil)))
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (do
                                               (assoc! draft :update ignored-update)
                                               :ignored)))
                   (assoc state :count (+ (:count state) 1))))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();
  session.update_mode();

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->state->to_string(), "{:count 2}");
}

TEST_F(SessionHooksTest, mutate_view_treats_nil_mutations_as_noops)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx nil)
                   (pixils.ui/mutate-view! ctx (:view ctx) nil)
                   (assoc state :safe? true)))})
  )");
  session.push_mode("patchable-mode", Roo::map({}));

  session.update_mode();

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_TRUE(Roo::is_truthy(
    *Roo::Dict::get_property(session.active_mode->state, Roo::keyword("safe?"))));
}

TEST_F(SessionHooksTest, mutate_view_targets_anonymous_descendant)
{
  runtime.eval(R"(
    (defun replacement-update [state _ctx]
      state)

    (pixils/defmode patchable-mode
      {:update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (head (pixils.ui/children ctx))
                                           (fn [draft]
                                             (assoc! draft
                                                     :update
                                                     replacement-update)))
                   state))
       :children [{:id "anonymous"
                   :update (fn [state _ctx] state)}]})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto child = session.active_mode->children[0];
  ASSERT_NE(child->owned_mode, nullptr);
  auto original_update = child->definition->update;

  session.update_mode();

  EXPECT_NE(child->definition->update, original_update);
}

TEST_F(SessionHooksTest, mutate_view_accepts_a_live_view_as_the_result)
{
  runtime.eval(R"(
    (defun source-update [state _ctx]
      state)
    (defun source-key-down [state _event _ctx]
      state)

    (pixils/defmode source-mode
      {:class :source
       :action-map {:key/f2 :game/source}
       :on-key-down source-key-down
       :update source-update})
    (pixils/defmode target-mode
      {:class :target
       :action-map {:key/f1 :game/target}
       :update (fn [state _ctx] state)})
    (pixils/defmode parent-mode
      {:update (fn [state ctx]
                 (let [children (pixils.ui/children ctx)
                       source (nth children 0)
                       target (nth children 1)]
                   (do
                     (pixils.ui/mutate-view! ctx target (fn [_draft] source))
                     state)))
       :children [{:mode 'source-mode :id "source"}
                  {:mode 'target-mode :id "target"}]})
  )");
  session.push_mode("parent-mode", Roo::Constant::NIL);
  ASSERT_EQ(session.active_mode->children.size(), 2u);
  auto source = session.active_mode->children[0];
  auto target = session.active_mode->children[1];

  session.update_mode();

  ASSERT_NE(target->owned_mode, nullptr);
  EXPECT_EQ(target->definition->class_names, source->definition->class_names);
  EXPECT_EQ(target->definition->update, source->definition->update);
  EXPECT_EQ(target->definition->on_key_down, source->definition->on_key_down);
  EXPECT_EQ(Roo::Dict::get_property(target->definition->action_map, Roo::keyword("key/f2"))
              ->to_string(),
            ":game/source");
}

TEST_F(SessionHooksTest, mutate_view_can_clear_update)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:init (fn [_state _ctx] {:count 0})
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :update nil)))
                   (assoc state :count (+ (:count state) 1))))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:count 1}");
  EXPECT_EQ(session.active_mode->definition->update, Roo::Constant::NIL);
}

TEST_F(SessionHooksTest, mutate_view_discards_update_when_hook_raises)
{
  runtime.eval(R"(
    (defun replacement-update [state _ctx]
      state)

    (pixils/defmode patchable-mode
      {:update (fn [_state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft
                                                     :update
                                                     replacement-update)))
                   (raise "update failed")))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto original_update = session.active_mode->definition->update;

  EXPECT_THROW(session.update_mode(), Roo::RaisedError);

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->update, original_update);
}

TEST_F(SessionHooksTest, mutate_view_replaces_class_action_map_and_input_hooks)
{
  runtime.eval(R"(
    (defun replacement-key-down [state _event _ctx]
      state)
    (defun replacement-key-up [state _event _ctx]
      state)
    (defun replacement-double-click [state _event _ctx]
      state)

    (pixils/defmode patchable-mode
      {:class :before
       :action-map {:key/f1 :game/old}
       :on-key-down (fn [state _event _ctx] state)
       :on-key-up (fn [state _event _ctx] state)
       :on-double-click (fn [state _event _ctx] state)
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft
                                                     :class [:after :interactive]
                                                     :action-map {:key/f2 :game/new-game}
                                                     :on-key-down replacement-key-down
                                                     :on-key-up replacement-key-up
                                                     :on-double-click replacement-double-click)))
                   state))})
  )");
  auto modes = runtime.lookup(Pixils::Script::ID__PIXILS__MODES);
  auto registered_value = Roo::Dict::get_property(modes, Roo::symbol("patchable-mode"));
  auto& registered_mode = Roo::obj<Pixils::Runtime::Mode>(*registered_value);
  auto registered_action_map = registered_mode.action_map;
  auto registered_key_down = registered_mode.on_key_down;
  auto registered_key_up = registered_mode.on_key_up;
  auto registered_double_click = registered_mode.on_double_click;
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto style_generation = session.active_mode->style_generation;
  auto style_view_generation = session.active_mode->style_view.generation();
  auto subtree_generation = session.active_mode->subtree_generation;

  session.update_mode();

  ASSERT_NE(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->class_names,
            (std::vector<std::string>{"after", "interactive"}));
  EXPECT_EQ(Roo::Dict::get_property(session.active_mode->definition->action_map,
                                    Roo::keyword("key/f2"))
              ->to_string(),
            ":game/new-game");
  EXPECT_EQ(session.active_mode->definition->on_key_down,
            runtime.lookup("replacement-key-down"));
  EXPECT_EQ(session.active_mode->definition->on_key_up,
            runtime.lookup("replacement-key-up"));
  EXPECT_EQ(session.active_mode->definition->on_double_click,
            runtime.lookup("replacement-double-click"));
  EXPECT_GT(session.active_mode->style_generation, style_generation);
  EXPECT_GT(session.active_mode->style_view.generation(), style_view_generation);
  EXPECT_GT(session.active_mode->subtree_generation, subtree_generation);

  EXPECT_EQ(registered_mode.class_names, (std::vector<std::string>{"before"}));
  EXPECT_EQ(registered_mode.action_map, registered_action_map);
  EXPECT_EQ(registered_mode.on_key_down, registered_key_down);
  EXPECT_EQ(registered_mode.on_key_up, registered_key_up);
  EXPECT_EQ(registered_mode.on_double_click, registered_double_click);
}

TEST_F(SessionHooksTest, mutate_view_replaces_render_and_remaining_input_hooks)
{
  runtime.eval(R"(
    (defun replacement-render [_state _ctx]
      nil)
    (defun replacement-input [state _event _ctx]
      state)

    (pixils/defmode patchable-mode
      {:render (fn [_state _ctx] nil)
       :on-key-held (fn [state _event _ctx] state)
       :on-mouse-down (fn [state _event _ctx] state)
       :on-mouse-up (fn [state _event _ctx] state)
       :on-click (fn [state _event _ctx] state)
       :on-mouse-enter (fn [state _event _ctx] state)
       :on-mouse-leave (fn [state _event _ctx] state)
       :on-mouse-motion (fn [state _event _ctx] state)
       :on-mouse-wheel (fn [state _event _ctx] state)
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc draft
                                                    :render replacement-render
                                                    :on-key-held {[:key/left-ctrl :key/space] replacement-input}
                                                    :on-mouse-down replacement-input
                                                    :on-mouse-up replacement-input
                                                    :on-click replacement-input
                                                    :on-mouse-enter replacement-input
                                                    :on-mouse-leave replacement-input
                                                    :on-mouse-motion replacement-input
                                                    :on-mouse-wheel replacement-input)))
                   state))})
  )");
  auto modes = runtime.lookup(Pixils::Script::ID__PIXILS__MODES);
  auto registered_value = Roo::Dict::get_property(modes, Roo::symbol("patchable-mode"));
  auto& registered_mode = Roo::obj<Pixils::Runtime::Mode>(*registered_value);
  auto registered_render = registered_mode.render;
  auto registered_key_held = registered_mode.on_key_held;
  auto registered_mouse_motion = registered_mode.on_mouse_motion;
  auto registered_click = registered_mode.on_click;
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto style_generation = session.active_mode->style_generation;
  auto style_view_generation = session.active_mode->style_view.generation();

  session.update_mode();

  ASSERT_NE(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->render, runtime.lookup("replacement-render"));
  auto held_key = Roo::vector({Roo::keyword("key/left-ctrl"), Roo::keyword("key/space")});
  EXPECT_EQ(Roo::Dict::get_property(session.active_mode->definition->on_key_held, held_key),
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_down,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_up,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_click, runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_enter,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_leave,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_motion,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->definition->on_mouse_wheel,
            runtime.lookup("replacement-input"));
  EXPECT_EQ(session.active_mode->style_generation, style_generation);
  EXPECT_EQ(session.active_mode->style_view.generation(), style_view_generation);

  EXPECT_EQ(registered_mode.render, registered_render);
  EXPECT_EQ(registered_mode.on_key_held, registered_key_held);
  EXPECT_EQ(registered_mode.on_mouse_motion, registered_mouse_motion);
  EXPECT_EQ(registered_mode.on_click, registered_click);
}

TEST_F(SessionHooksTest, mutate_view_can_clear_class_action_map_and_input_hooks)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:class :before
       :action-map {:key/f1 :game/old}
       :on-key-down (fn [state _event _ctx] state)
       :on-key-up (fn [state _event _ctx] state)
       :on-double-click (fn [state _event _ctx] state)
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft
                                                     :class nil
                                                     :action-map nil
                                                     :on-key-down nil
                                                     :on-key-up nil
                                                     :on-double-click nil)))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();

  EXPECT_TRUE(session.active_mode->definition->class_names.empty());
  EXPECT_EQ(session.active_mode->definition->action_map, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_key_down, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_key_up, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_double_click, Roo::Constant::NIL);
}

TEST_F(SessionHooksTest, mutate_view_can_clear_render_and_remaining_input_hooks)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:render (fn [_state _ctx] nil)
       :on-key-held (fn [state _event _ctx] state)
       :on-mouse-down (fn [state _event _ctx] state)
       :on-mouse-up (fn [state _event _ctx] state)
       :on-click (fn [state _event _ctx] state)
       :on-mouse-enter (fn [state _event _ctx] state)
       :on-mouse-leave (fn [state _event _ctx] state)
       :on-mouse-motion (fn [state _event _ctx] state)
       :on-mouse-wheel (fn [state _event _ctx] state)
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft
                                                     :render nil
                                                     :on-key-held nil
                                                     :on-mouse-down nil
                                                     :on-mouse-up nil
                                                     :on-click nil
                                                     :on-mouse-enter nil
                                                     :on-mouse-leave nil
                                                     :on-mouse-motion nil
                                                     :on-mouse-wheel nil)))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();

  EXPECT_EQ(session.active_mode->definition->render, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_key_held, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_down, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_up, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_click, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_enter, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_leave, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_motion, Roo::Constant::NIL);
  EXPECT_EQ(session.active_mode->definition->on_mouse_wheel, Roo::Constant::NIL);
}

TEST_F(SessionHooksTest, mutated_held_key_map_and_mouse_motion_hooks_are_dispatched)
{
  runtime.eval(R"(
    (defun replacement-held [state _event _ctx]
      (assoc state :held? true))
    (defun replacement-motion [state _event _ctx]
      (assoc state :motion? true))

    (pixils/defmode patchable-mode
      {:init (fn [_state _ctx] {:held? false
                                :motion? false})
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc draft
                                                    :on-key-held {:key/space replacement-held}
                                                    :on-mouse-motion replacement-motion)))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  session.update_mode();
  session.active_mode->bounds = {0, 0, 100, 100};
  input().key_down(SDLK_SPACE);
  input().mouse_move({50, 50});
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:held? true :motion? true}");
}

TEST_F(SessionHooksTest, mutate_view_equal_class_does_not_dirty_or_detach_view)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:class :unchanged
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :class [:unchanged])))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto style_generation = session.active_mode->style_generation;
  auto style_view_generation = session.active_mode->style_view.generation();

  session.update_mode();

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->style_generation, style_generation);
  EXPECT_EQ(session.active_mode->style_view.generation(), style_view_generation);
}

TEST_F(SessionHooksTest, mutate_view_isolates_nested_maps_until_commit)
{
  runtime.eval(R"(
    (defun original-held [state _event _ctx]
      state)
    (defun replacement-held [state _event _ctx]
      state)

    (pixils/defmode patchable-mode
      {:action-map {:key/f2 {:action :game/new-game
                             :payload {:source :original}}}
       :on-key-held {:key/space original-held}
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (do
                                               (assoc-in! draft
                                                          [:action-map :key/f2 :payload :source]
                                                          :mutated)
                                               (assoc-in! draft
                                                          [:on-key-held :key/space]
                                                          replacement-held)
                                               (raise "mutation failed"))))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  EXPECT_THROW(session.update_mode(), Roo::RaisedError);

  auto binding = Roo::Dict::get_property(session.active_mode->definition->action_map,
                                         Roo::keyword("key/f2"));
  auto payload = Roo::Dict::get_property(binding, Roo::keyword("payload"));
  EXPECT_EQ(Roo::Dict::get_property(payload, Roo::keyword("source"))->to_string(),
            ":original");
  EXPECT_EQ(Roo::Dict::get_property(session.active_mode->definition->on_key_held,
                                    Roo::keyword("key/space")),
            runtime.lookup("original-held"));
  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
}

TEST_F(SessionHooksTest, mutate_view_ignores_unsupported_keys)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :bounds {:x 0 :y 0})))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto original_update = session.active_mode->definition->update;

  session.update_mode();

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->update, original_update);
}

TEST_F(SessionHooksTest, mutate_view_rejects_non_keyword_class_entries)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:class :original
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :class [:valid 42])))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);

  EXPECT_THROW(session.update_mode(), Roo::TypeError);

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->class_names,
            (std::vector<std::string>{"original"}));
}

TEST_F(SessionHooksTest, mutate_view_rejects_invalid_supported_member)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :update 42)))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto original_update = session.active_mode->definition->update;

  EXPECT_THROW(session.update_mode(), Roo::TypeError);

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->update, original_update);
}

TEST_F(SessionHooksTest, mutate_view_rejects_invalid_on_key_held)
{
  runtime.eval(R"(
    (pixils/defmode patchable-mode
      {:on-key-held (fn [state _event _ctx] state)
       :update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc! draft :on-key-held 42)))
                   state))})
  )");
  session.push_mode("patchable-mode", Roo::Constant::NIL);
  auto original_key_held = session.active_mode->definition->on_key_held;

  EXPECT_THROW(session.update_mode(), Roo::TypeError);

  EXPECT_EQ(session.active_mode->owned_mode, nullptr);
  EXPECT_EQ(session.active_mode->definition->on_key_held, original_key_held);
}

TEST_F(SessionHooksTest, push_mode_with_callable_init_hook_is_invoked)
{
  // Given
  runtime.eval("(pixils/defmode init-mode {:init (fn [state ctx] 77)})");

  // When
  session.push_mode("init-mode", Roo::Constant::NIL);

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(77));
}

TEST_F(SessionHooksTest, push_mode_with_symbol_init_hook_resolves_and_invokes)
{
  // Given
  runtime.eval("(defun my-init [state ctx] 55)");
  runtime.eval("(pixils/defmode symbol-mode {:init 'test/my-init})");

  // When
  session.push_mode("symbol-mode", Roo::Constant::NIL);

  // Then
  EXPECT_TRUE(session.active_mode->state->is_number(55));
}

TEST_F(SessionHooksTest, push_mode_with_symbol_content_size_hook_resolves)
{
  // Given
  runtime.eval("(defun my-content-size [state ctx] {:w 10 :h 20})");
  runtime.eval("(pixils/defmode symbol-mode {:content-size 'test/my-content-size})");

  // When
  session.push_mode("symbol-mode", Roo::Constant::NIL);

  // Then
  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_NE(session.active_mode->definition, nullptr);
  EXPECT_EQ(session.active_mode->definition->content_size->type, Roo::Value::Type::FUNCTION);
}

TEST_F(SessionHooksTest, root_mode_on_key_down_hook_is_invoked)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:count 0 :last-key nil})
       :on-key-down (fn [state event ctx]
                      (assoc (assoc state :last-key (:key event))
                             :count (+ (:count state) 1)))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  // When
  input().key_down(SDLK_SPACE);
  session.update_mode();

  // Then
  EXPECT_EQ(session.active_mode->state->to_string(), "{:count 1 :last-key :key/space}");
}

TEST_F(SessionHooksTest, key_down_push_pop_does_not_replay_into_new_active_mode)
{
  runtime.eval(R"(
    (pixils/defmode inventory-mode
      {:on-key-down (fn [state event ctx]
                      (if (= (:key event) :key/I)
                        (do
                          (pixils/pop-mode!)
                          state)
                        state))})

    (pixils/defmode root-mode
      {:on-key-down (fn [state event ctx]
                      (if (= (:key event) :key/I)
                        (do
                          (pixils/push-mode! 'inventory-mode)
                          state)
                        state))})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);

  input().key_down(SDLK_I);
  update_cycle();
  ASSERT_EQ(session.active_mode->definition->name, "inventory-mode");

  update_cycle();
  EXPECT_EQ(session.active_mode->definition->name, "inventory-mode");

  input().key_up(SDLK_I);
  update_cycle();

  input().key_down(SDLK_I);
  update_cycle();
  ASSERT_EQ(session.active_mode->definition->name, "root-mode");

  update_cycle();
  EXPECT_EQ(session.active_mode->definition->name, "root-mode");
}

TEST_F(SessionHooksTest, root_mode_on_key_up_hook_is_invoked)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:count 0 :last-key nil})
       :on-key-up (fn [state event ctx]
                    (assoc (assoc state :last-key (:key event))
                           :count (+ (:count state) 1)))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  // When
  input().key_down(SDLK_SPACE);
  input().clear_transients();
  input().key_up(SDLK_SPACE);
  session.update_mode();

  // Then
  EXPECT_EQ(session.active_mode->state->to_string(), "{:count 1 :last-key :key/space}");
}

TEST_F(SessionHooksTest, root_mode_action_map_emits_matching_action_event)
{
  runtime.eval(R"(
    (pixils/defmode action-mode
      {:init (fn [state ctx] {:count 0 :last-payload nil})
       :action-map {:key/f2 {:action :game/new-game
                             :payload {:source :action-map}}}
       :on {:game/new-game (fn [state event ctx]
                             (assoc (assoc state :count (+ (:count state) 1))
                                    :last-payload (:payload event)))}})
  )");

  session.push_mode("action-mode", Roo::Constant::NIL);

  input().key_down(SDLK_F2);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(),
            "{:count 1 :last-payload {:source :action-map}}");
}

TEST_F(SessionHooksTest, focused_child_stopping_key_down_prevents_action_map_dispatch)
{
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx] {:keys 0})
       :on-key-down (fn [state event ctx]
                      (do (pixils.ui/stop-propagation! event)
                          (assoc state :keys (+ (:keys state) 1))))})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:keys 0}
                              :actions 0})
       :action-map {:key/space :root/action}
       :on {:root/action (fn [state event ctx]
                           (assoc state :actions (+ (:actions state) 1)))}
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.active_mode->bounds = {0, 0, 200, 200};
  session.active_mode->children[0]->bounds = {20, 20, 100, 100};

  input().mouse_down({50, 50});
  session.update_mode();
  input().clear_transients();

  input().key_down(SDLK_SPACE);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:keys 1} :actions 0}");
}

TEST_F(SessionHooksTest, root_mode_action_map_matches_modifier_vector_shortcuts)
{
  runtime.eval(R"(
    (pixils/defmode action-mode
      {:init (fn [state ctx] {:tag :none})
       :action-map {[:key/shift :key/f5] :help/about}
       :on {:help/about (fn [state event ctx]
                          (assoc state :tag :matched))}})
  )");

  session.push_mode("action-mode", Roo::Constant::NIL);

  input().key_down(SDLK_LSHIFT);
  input().clear_transients();
  input().key_down(SDLK_F5);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:tag :matched}");
}

TEST_F(SessionHooksTest, ui_children_returns_child_views_for_view_and_hook_context)
{
  runtime.eval(R"(
    (pixils/defmode child-mode {})
    (pixils/defmode parent-mode
      {:init (fn [state ctx] {:from-ctx nil :from-view nil :first-child-id nil})
       :update (fn [state ctx]
                 (let [children-from-ctx (pixils.ui/children ctx)
                       children-from-view (pixils.ui/children (:view ctx))
                       first-child (head children-from-ctx)]
                   {:from-ctx (count children-from-ctx)
                    :from-view (count children-from-view)
                    :first-child-id (:id first-child)}))
       :children [{:mode 'child-mode}]})
  )");

  session.push_mode("parent-mode", Roo::Constant::NIL);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(),
            "{:from-ctx 1 :from-view 1 :first-child-id \"child-mode-0\"}");
}

TEST_F(SessionHooksTest, root_mode_on_key_held_function_is_invoked_once_per_frame)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:count 0 :held-count 0})
       :on-key-held (fn [state event ctx]
                      (assoc (assoc state :held-count (count (:held-keys event)))
                             :count (+ (:count state) 1)))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  // When
  input().key_down(SDLK_LCTRL);
  input().clear_transients();
  input().key_down(SDLK_SPACE);
  session.update_mode();

  // Then
  EXPECT_EQ(session.active_mode->state->to_string(), "{:count 1 :held-count 2}");
}

TEST_F(SessionHooksTest, root_mode_on_key_held_map_prefers_more_specific_combo_match)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:tag :none})
       :on-key-held {:key/left-ctrl (fn [state event ctx]
                                      (assoc state :tag :single))
                     [:key/left-ctrl :key/space] (fn [state event ctx]
                                                   (assoc state :tag :combo))}})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  // When
  input().key_down(SDLK_LCTRL);
  input().clear_transients();
  input().key_down(SDLK_SPACE);
  session.update_mode();

  // Then
  EXPECT_EQ(session.active_mode->state->to_string(), "{:tag :combo}");
}

TEST_F(SessionHooksTest, keyboard_event_to_text_appends_printable_text_in_key_down_hook)
{
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:value ""})
       :on-key-down (fn [state event ctx]
                      (if-let [text (pixils.keyboard/event->text event)]
                        (assoc state :value (str (:value state) text))
                        state))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  input().key_down(SDLK_A);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:value \"a\"}");
}

TEST_F(SessionHooksTest, keyboard_event_to_text_handles_shifted_and_punctuation_keys)
{
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:value ""})
       :on-key-down (fn [state event ctx]
                      (if-let [text (pixils.keyboard/event->text event)]
                        (assoc state :value (str (:value state) text))
                        state))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  input().key_down(SDLK_LSHIFT);
  input().clear_transients();
  input().key_down(SDLK_1);
  session.update_mode();
  EXPECT_EQ(session.active_mode->state->to_string(), "{:value \"!\"}");

  input().clear_transients();
  input().key_up(SDLK_1);
  input().key_up(SDLK_LSHIFT);
  session.update_mode();
  input().clear_transients();

  input().key_down(SDLK_COMMA);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:value \"!,\"}");
}

TEST_F(SessionHooksTest, keyboard_event_to_text_handles_mode_key_as_altgr)
{
  runtime.eval(R"(
    (pixils/defmode key-mode
      {:init (fn [state ctx] {:value ""})
       :on-key-down (fn [state event ctx]
                      (if-let [text (pixils.keyboard/event->text event)]
                        (assoc state :value (str (:value state) text))
                        state))})
  )");
  session.push_mode("key-mode", Roo::Constant::NIL);

  input().key_down(SDLK_MODE);
  input().clear_transients();
  input().key_down(SDLK_7);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:value \"{\"}");
}

TEST_F(SessionHooksTest, focused_child_mode_on_key_down_bubbles_to_root_mode)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx] {:keys 0})
       :on-key-down (fn [state event ctx]
                      (assoc state :keys (+ (:keys state) 1)))})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:keys 0}
                              :root-keys 0})
       :on-key-down (fn [state event ctx]
                      (assoc state :root-keys (+ (:root-keys state) 1)))
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");
  session.push_mode("root-mode", Roo::Constant::NIL);
  session.active_mode->bounds = {0, 0, 200, 200};
  session.active_mode->children[0]->bounds = {20, 20, 100, 100};

  input().mouse_down({50, 50});
  session.update_mode();
  input().clear_transients();

  // When
  input().key_down(SDLK_SPACE);
  session.update_mode();

  // Then
  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:keys 1} :root-keys 1}");
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  EXPECT_EQ(session.active_mode->children[0]->state->to_string(), "{:keys 1}");
}

TEST_F(SessionHooksTest, focused_child_key_down_emitted_event_reaches_root_mode)
{
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx] {:keys 0})
       :on-key-down (fn [state event ctx]
                      (do
                        (pixils.ui/emit! (:view ctx) :child/change {:value true})
                        (assoc state :keys (+ (:keys state) 1))))})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:keys 0}
                              :changes 0})
       :on {:child/change
            (fn [state event ctx]
              (assoc state :changes (+ (:changes state) 1)))}
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");
  session.push_mode("root-mode", Roo::Constant::NIL);
  session.active_mode->bounds = {0, 0, 200, 200};
  session.active_mode->children[0]->bounds = {20, 20, 100, 100};

  input().mouse_down({50, 50});
  session.update_mode();
  input().clear_transients();

  input().key_down(SDLK_SPACE);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:keys 1} :changes 1}");
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  EXPECT_EQ(session.active_mode->children[0]->state->to_string(), "{:keys 1}");
}

TEST_F(SessionHooksTest, child_mode_focused_in_init_receives_key_down)
{
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx]
               (do (pixils.ui/focus! ctx)
                   {:keys 0}))
       :on-key-down (fn [state event ctx]
                      (assoc state :keys (+ (:keys state) 1)))})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:keys 0}})
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  update_cycle();

  ASSERT_TRUE(session.focus_state.has_focus());
  ASSERT_EQ(session.focus_state.focused.lock().get(),
            session.active_mode->children[0].get());

  input().key_down(SDLK_SPACE);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:keys 1}}");
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  EXPECT_EQ(session.active_mode->children[0]->state->to_string(), "{:keys 1}");
}

TEST_F(SessionHooksTest, focused_child_key_stop_propagation_prevents_root_key_hook)
{
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx] {:keys 0})
       :on-key-down (fn [state event ctx]
                      (do (pixils.ui/stop-propagation! event)
                          (assoc state :keys (+ (:keys state) 1))))})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:keys 0}
                              :root-keys 0})
       :on-key-down (fn [state event ctx]
                      (assoc state :root-keys (+ (:root-keys state) 1)))
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");
  session.push_mode("root-mode", Roo::Constant::NIL);
  session.active_mode->bounds = {0, 0, 200, 200};
  session.active_mode->children[0]->bounds = {20, 20, 100, 100};

  input().mouse_down({50, 50});
  session.update_mode();
  input().clear_transients();

  input().key_down(SDLK_SPACE);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:keys 1} :root-keys 0}");
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  EXPECT_EQ(session.active_mode->children[0]->state->to_string(), "{:keys 1}");
}

TEST_F(SessionHooksTest, focused_child_mode_on_key_held_bubbles_to_root_mode)
{
  runtime.eval(R"(
    (pixils/defmode child-mode
      {:focusable true
       :init (fn [state ctx] {:tag :none})
       :on-key-held {[:key/left-ctrl :key/space] (fn [state event ctx]
                                                   (assoc state :tag :combo))}})
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:child {:tag :none}
                              :root-held 0})
       :on-key-held {[:key/left-ctrl :key/space] (fn [state event ctx]
                                                   (assoc state :root-held
                                                                (+ (:root-held state) 1)))}
       :children [{:mode 'child-mode
                   :id "child"
                   :state (pixils.ui/bind-state :child)}]})
  )");
  session.push_mode("root-mode", Roo::Constant::NIL);
  session.active_mode->bounds = {0, 0, 200, 200};
  session.active_mode->children[0]->bounds = {20, 20, 100, 100};

  input().mouse_down({50, 50});
  session.update_mode();
  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:tag :none} :root-held 0}");
  input().clear_transients();

  input().key_down(SDLK_LCTRL);
  input().clear_transients();
  input().key_down(SDLK_SPACE);
  session.update_mode();

  EXPECT_EQ(session.active_mode->state->to_string(), "{:child {:tag :combo} :root-held 1}");
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  EXPECT_EQ(session.active_mode->children[0]->state->to_string(), "{:tag :combo}");
}
