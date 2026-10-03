
#include "../render_fixture.h"

#include <gtest/gtest.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

using FrameCycleTest = RenderFixture;

namespace
{
  void expect_active_frame_state(Pixils::Runtime::Session& session,
                                 const std::string& mode_name,
                                 const std::string& marker,
                                 const std::string& changed_key)
  {
    ASSERT_NE(session.active_mode, nullptr);
    ASSERT_NE(session.active_mode->definition, nullptr);
    EXPECT_EQ(session.active_mode->definition->name, mode_name);

    auto actual_marker =
      Roo::Dict::get_property(session.active_mode->state, Roo::keyword("marker"));
    ASSERT_NE(actual_marker, nullptr);
    EXPECT_EQ(actual_marker->str(), marker);

    auto changed =
      Roo::Dict::get_property(session.active_mode->state, Roo::keyword(changed_key));
    ASSERT_NE(changed, nullptr);
    EXPECT_TRUE(Roo::is_truthy(*changed));
  }
} // namespace

TEST_F(FrameCycleTest, init_hook_sets_initial_state)
{
  // Given
  runtime.eval("(pixils/defmode test-mode {:init (fn [state ctx] {:x 42})})");

  // When
  session.push_mode("test-mode", Roo::Constant::NIL);

  // Then
  auto state = session.active_mode->state;
  auto x = Roo::Dict::get_property(state, Roo::keyword("x"));
  EXPECT_EQ(x->num().get_int(), 42);
}

TEST_F(FrameCycleTest, update_hook_receives_and_returns_new_state)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode test-mode {
      :init   (fn [state ctx] {:count 0})
      :update (fn [state ctx] (prn "update!") (assoc state :count (+ (:count state) 1)))
    })
  )");
  session.push_mode("test-mode", Roo::Constant::NIL);

  // When
  session.update_mode();

  // Then
  auto state = session.active_mode->state;
  auto count = Roo::Dict::get_property(state, Roo::keyword("count"));
  EXPECT_EQ(count->num().get_int(), 1);
}

TEST_F(FrameCycleTest, render_hook_produces_fill_rect_draw_op)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode test-mode {
      :render (fn [state ctx]
                (pixils.render/rect!
                  {:x 10 :y 20}
                  {:x 50 :y 60}
                  {:fill true}))
    })
  )");
  session.push_mode("test-mode", Roo::Constant::NIL);

  // When
  session.render_mode();

  // Then
  auto& ops = render_target()->render_ops;
  ASSERT_EQ(ops.size(), 1u);
  EXPECT_EQ(ops[0].type, RenderOpType::FILL_RECT);
  EXPECT_EQ(ops[0].rendered_rect.x, 10);
  EXPECT_EQ(ops[0].rendered_rect.y, 20);
  EXPECT_EQ(ops[0].rendered_rect.w, 40);
  EXPECT_EQ(ops[0].rendered_rect.h, 40);
}

TEST_F(FrameCycleTest, mutated_render_hook_is_used_on_the_next_render)
{
  runtime.eval(R"(
    (defun replacement-render [_state _ctx]
      (pixils.render/rect! {:x 3 :y 4}
                           {:x 13 :y 24}
                           {:fill true}))

    (pixils/defmode test-mode
      {:update (fn [state ctx]
                 (do
                   (pixils.ui/mutate-view! ctx
                                           (fn [draft]
                                             (assoc draft :render replacement-render)))
                   state))})
  )");
  session.push_mode("test-mode", Roo::Constant::NIL);

  session.update_mode();
  session.render_mode();

  auto& ops = render_target()->render_ops;
  ASSERT_EQ(ops.size(), 1u);
  EXPECT_EQ(ops[0].type, RenderOpType::FILL_RECT);
  EXPECT_EQ(ops[0].rendered_rect.x, 3);
  EXPECT_EQ(ops[0].rendered_rect.y, 4);
  EXPECT_EQ(ops[0].rendered_rect.w, 10);
  EXPECT_EQ(ops[0].rendered_rect.h, 20);
}

TEST_F(FrameCycleTest, render_hook_receives_render_context_with_buffer_dimensions)
{
  // Given - render_ctx.buffer_dim is {320, 200} per RenderFixture
  runtime.eval(R"(
    (pixils/defmode test-mode {
      :render (fn [state ctx]
                (let [dim (:buffer-size ctx)]
                  (pixils.render/rect!
                    (merge {:x 0 :y 0} dim)
                    {:fill true})))
    })
  )");
  session.push_mode("test-mode", Roo::Constant::NIL);

  // When
  session.render_mode();

  // Then
  auto& ops = render_target()->render_ops;
  ASSERT_EQ(ops.size(), 1u);
  EXPECT_EQ(ops[0].rendered_rect.w, 320);
  EXPECT_EQ(ops[0].rendered_rect.h, 200);
}

TEST_F(FrameCycleTest, full_frame_cycle_init_update_render)
{
  // Given
  runtime.eval(R"(
    (pixils/defmode test-mode {
      :init   (fn [state ctx] {:ticks 0})
      :update (fn [state ctx] (assoc state :ticks (+ (:ticks state) 1)))
      :render (fn [state ctx]
                (pixils.render/rect!
                  {:x 0 :y 0}
                  {:x (:ticks state) :y (:ticks state)}
                  {:fill true}))
    })
  )");

  // When
  session.push_mode("test-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  // Then
  auto count = Roo::Dict::get_property(session.active_mode->state, Roo::keyword("ticks"));
  EXPECT_EQ(count->num().get_int(), 1);

  auto& ops = render_target()->render_ops;
  ASSERT_EQ(ops.size(), 1u);
  EXPECT_EQ(ops[0].rendered_rect.w, 1);
  EXPECT_EQ(ops[0].rendered_rect.h, 1);
}

TEST_F(FrameCycleTest, three_deep_render_composition_preserves_underlying_frame_state)
{
  runtime.eval(R"(
    (pixils/defmode bottom-mode
      {:after-layout (fn [state ctx] (assoc state :render-synced? true))})
    (pixils/defmode middle-mode
      {:compose {:render :pass}
       :after-layout (fn [state ctx] (assoc state :render-synced? true))})
    (pixils/defmode top-mode
      {:compose {:render :pass}})
  )");

  session.push_mode("bottom-mode", runtime.eval("{:marker \"bottom\"}"));
  session.push_mode("middle-mode", runtime.eval("{:marker \"middle\"}"));
  session.push_mode("top-mode", runtime.eval("{:marker \"top\"}"));

  session.render_mode();

  session.pop_mode();
  expect_active_frame_state(session, "middle-mode", "middle", "render-synced?");

  session.pop_mode();
  expect_active_frame_state(session, "bottom-mode", "bottom", "render-synced?");
}

TEST_F(FrameCycleTest, three_deep_update_composition_preserves_underlying_frame_state)
{
  runtime.eval(R"(
    (pixils/defmode bottom-mode
      {:update (fn [state ctx] (assoc state :updated? true))})
    (pixils/defmode middle-mode
      {:compose {:update :pass}
       :update (fn [state ctx] (assoc state :updated? true))})
    (pixils/defmode top-mode
      {:compose {:update :pass}})
  )");

  session.push_mode("bottom-mode", runtime.eval("{:marker \"bottom\"}"));
  session.push_mode("middle-mode", runtime.eval("{:marker \"middle\"}"));
  session.push_mode("top-mode", runtime.eval("{:marker \"top\"}"));

  session.update_mode();

  session.pop_mode();
  expect_active_frame_state(session, "middle-mode", "middle", "updated?");

  session.pop_mode();
  expect_active_frame_state(session, "bottom-mode", "bottom", "updated?");
}

TEST_F(FrameCycleTest, underlying_update_event_bubbles_once_without_self_delivery)
{
  runtime.eval(R"(
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:received 0
                              :seen-during-update 0})
       :update (fn [state ctx]
                 (assoc state :seen-during-update (:received state)))
       :on {:signal (fn [state event ctx]
                      (do (pixils.ui/emit! (:view ctx) :signal nil)
                          (assoc state :received (inc (:received state)))))}})
    (pixils/defmode middle-mode
      {:init (fn [state ctx] {:emitted? false
                              :self-received 0})
       :update (fn [state ctx]
                 (do (unless (:emitted? state)
                       (pixils.ui/emit! (:view ctx) :signal nil))
                     (assoc state :emitted? true)))
       :on {:signal (fn [state event ctx]
                      (assoc state :self-received (inc (:self-received state))))}})
    (pixils/defmode active-mode
      {:init (fn [state ctx] {:received 0})
       :on {:signal (fn [state event ctx]
                      (assoc state :received (inc (:received state))))}})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.push_mode("middle-mode", Roo::Constant::NIL,
                    runtime.eval("{:compose {:update :pass}}"));
  session.push_mode("active-mode", Roo::Constant::NIL,
                    runtime.eval("{:compose {:update :pass}}"));

  session.update_mode();

  auto root = session.ctx_stack[0];
  auto middle = session.ctx_stack[1];
  EXPECT_EQ(root->state->to_string(), "{:received 1 :seen-during-update 0}");
  EXPECT_EQ(middle->state->to_string(), "{:emitted? true :self-received 0}");
  EXPECT_EQ(session.active_mode->state->to_string(), "{:received 0}");

  session.update_mode();
  EXPECT_EQ(root->state->to_string(), "{:received 1 :seen-during-update 1}");
}

TEST_F(FrameCycleTest, scoped_underlying_update_event_bubbles_through_owner_and_frames)
{
  runtime.eval(R"(
    (pixils/defmode root-mode
      {:init (fn [state ctx] {:received 0})
       :on {:signal (fn [state event ctx]
                      (assoc state :received (inc (:received state))))}})
    (pixils/defcomponent scope-component
      {:init (fn [state ctx] {:updates 0
                              :emitted? false
                              :self-received 0})
       :update (fn [state ctx]
                 (do (when (and (> (:updates state) 0)
                                (not (:emitted? state)))
                       (pixils.ui/emit! (:view ctx) :signal nil))
                     (assoc (assoc state :updates (inc (:updates state)))
                            :emitted? (> (:updates state) 0))))
       :on {:signal (fn [state event ctx]
                      (assoc state :self-received (inc (:self-received state))))}})
    (pixils/defmode owner-mode
      {:init (fn [state ctx] {:pushed? false
                              :received 0
                              :scope {:updates 0
                                      :emitted? false
                                      :self-received 0}})
       :update (fn [state ctx]
                 (do (unless (:pushed? state)
                       (pixils/push-mode! 'popup-mode {}
                                          {:compose {:update {:pass [{:view (head (pixils.ui/children ctx))}]}}}))
                     (assoc state :pushed? true)))
       :on {:signal (fn [state event ctx]
                      (assoc state :received (inc (:received state))))}
       :children [{:component 'scope-component
                   :id "scope"
                   :state (pixils.ui/bind-state :scope)}]})
    (pixils/defmode popup-mode
      {:init (fn [state ctx] {:received 0})
       :on {:signal (fn [state event ctx]
                      (assoc state :received (inc (:received state))))}})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.push_mode("owner-mode", Roo::Constant::NIL,
                    runtime.eval("{:compose {:update :pass}}"));
  session.update_mode();
  ASSERT_TRUE(session.process_messages());
  ASSERT_EQ(session.active_mode->definition->name, "popup-mode");

  session.update_mode();

  auto root = session.ctx_stack[0];
  auto owner = session.ctx_stack[1];
  auto scope = owner->children[0];
  EXPECT_EQ(root->state->to_string(), "{:received 1}");
  EXPECT_EQ(Roo::Dict::get_property(owner->state, Roo::keyword("received"))->num().get_int(),
            1);
  EXPECT_EQ(scope->state->to_string(),
            "{:updates 2 :emitted? true :self-received 0}");
  EXPECT_EQ(session.active_mode->state->to_string(), "{:received 0}");

  session.update_mode();
  EXPECT_EQ(root->state->to_string(), "{:received 1}");
}

TEST_F(FrameCycleTest, push_time_full_update_pass_updates_the_underlying_frame)
{
  runtime.eval(R"(
    (pixils/defmode bottom-mode
      {:update (fn [state ctx] (assoc state :updated? true))})
    (pixils/defmode top-mode {})
  )");

  session.push_mode("bottom-mode", runtime.eval("{:marker \"bottom\"}"));
  session.push_mode("top-mode",
                    Roo::Constant::NIL,
                    runtime.eval("{:compose {:update :pass}}"));

  session.update_mode();
  session.pop_mode();

  expect_active_frame_state(session, "bottom-mode", "bottom", "updated?");
}

TEST_F(FrameCycleTest, push_time_update_block_overrides_definition_level_pass)
{
  runtime.eval(R"(
    (pixils/defmode bottom-mode
      {:update (fn [state ctx] (assoc state :updated? true))})
    (pixils/defmode top-mode
      {:compose {:update :pass}})
  )");

  session.push_mode("bottom-mode", runtime.eval("{:marker \"bottom\"}"));
  session.push_mode("top-mode",
                    Roo::Constant::NIL,
                    runtime.eval("{:compose {:update :block}}"));

  session.update_mode();
  session.pop_mode();

  EXPECT_EQ(
    Roo::Dict::get_property(session.active_mode->state, Roo::keyword("updated?"))->type,
    Roo::Value::Type::NIL);
}

TEST_F(FrameCycleTest, empty_update_pass_skips_the_underlay_and_reaches_its_update_policy)
{
  runtime.eval(R"(
    (pixils/defmode coordinator-mode
      {:update (fn [state ctx]
                 (merge state
                        {:updated? true
                         :event-visible-during-update?
                         (:event-received? state)}))
       :on {:coordinate
            (fn [state event ctx]
              (pixils.ui/stop-propagation! event)
              (assoc state :event-received? true))}})

    (pixils/defmode intermediate-mode
      {:update (fn [state ctx] (assoc state :updated? true))
       :on {:coordinate
            (fn [state event ctx]
              (pixils.ui/stop-propagation! event)
              (assoc state :event-received? true))}})

    (pixils/defmode top-mode
      {:update
       (fn [state ctx]
         (unless (:emitted? state)
           (pixils.ui/emit! (:view ctx) :coordinate nil))
         (assoc state :emitted? true))})
  )");

  session.push_mode("coordinator-mode", runtime.eval("{:marker \"coordinator\"}"));
  session.push_mode("intermediate-mode",
                    runtime.eval("{:marker \"intermediate\"}"),
                    runtime.eval("{:compose {:update :pass}}"));
  session.push_mode("top-mode",
                    Roo::Constant::NIL,
                    runtime.eval("{:compose {:update {:pass []}}}"));

  session.update_mode();

  session.pop_mode();
  EXPECT_EQ(session.active_mode->definition->name, "intermediate-mode");
  EXPECT_EQ(
    Roo::Dict::get_property(session.active_mode->state, Roo::keyword("updated?"))->type,
    Roo::Value::Type::NIL);
  EXPECT_EQ(
    Roo::Dict::get_property(session.active_mode->state, Roo::keyword("event-received?"))
      ->type,
    Roo::Value::Type::NIL);

  session.pop_mode();
  expect_active_frame_state(session, "coordinator-mode", "coordinator", "updated?");
  EXPECT_TRUE(Roo::is_truthy(
    *Roo::Dict::get_property(session.active_mode->state, Roo::keyword("event-received?"))));
  EXPECT_TRUE(
    Roo::is_truthy(*Roo::Dict::get_property(session.active_mode->state,
                                            Roo::keyword("event-visible-during-update?"))));
}
