#include "../../render_fixture.h"

#include <pixils/ui/view_layout.h>

#include <gtest/gtest.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>
#include <sdl3_mock/mock_resources.h>

using ScrollPaneTest = RenderFixture;

namespace
{
  bool rect_eq(const SDL_Rect& a, const SDL_Rect& b)
  {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
  }

  bool has_fill_rect(const std::vector<RenderOperation>& ops, const SDL_Rect& rect)
  {
    for (const auto& op : ops)
    {
      if (op.type == RenderOpType::FILL_RECT && rect_eq(op.rendered_rect, rect))
      {
        return true;
      }
      if (has_fill_rect(op.sub_ops, rect)) return true;
    }
    return false;
  }

  bool has_render_copy_with_sub_fill_rect(const std::vector<RenderOperation>& ops,
                                          const SDL_Rect& copy_rect,
                                          const SDL_Rect& fill_rect)
  {
    for (const auto& op : ops)
    {
      if (op.type == RenderOpType::RENDER_COPY && rect_eq(op.rendered_rect, copy_rect) &&
          has_fill_rect(op.sub_ops, fill_rect))
      {
        return true;
      }
      if (has_render_copy_with_sub_fill_rect(op.sub_ops, copy_rect, fill_rect))
      {
        return true;
      }
    }
    return false;
  }

  bool has_render_copy_rect(const std::vector<RenderOperation>& ops, const SDL_Rect& rect)
  {
    for (const auto& op : ops)
    {
      if (op.type == RenderOpType::RENDER_COPY && rect_eq(op.rendered_rect, rect))
      {
        return true;
      }
      if (has_render_copy_rect(op.sub_ops, rect)) return true;
    }
    return false;
  }

  Roo::sptr_val get_key(const Roo::sptr_val& value, const std::string& key)
  {
    return Roo::Dict::get_property(value, Roo::keyword(key));
  }

  int offset_y(const std::shared_ptr<Pixils::Runtime::View>& view)
  {
    auto offset = get_key(view->ui_state, "offset");
    if (!offset || offset->type == Roo::Value::Type::NIL) return 0;
    auto y = get_key(offset, "y");
    return y ? y->num().get_int() : 0;
  }

  bool layout_active_mode(Roo::Runtime& runtime, Pixils::Runtime::Session& session)
  {
    return Pixils::UI::layout_view_tree(session.active_mode,
                                        {0,
                                         0,
                                         session.render_ctx.buffer_dim.w,
                                         session.render_ctx.buffer_dim.h},
                                        runtime,
                                        session.hook_args.render_args[1]);
  }
} // namespace

TEST_F(ScrollPaneTest, fill_width_tree_view_layout_converges_without_state_changes)
{
  runtime.eval(R"(
    (pixils/defmode root-mode
      {:style {:width 120 :height 80}
       :children [(pixils.ui.tree-view/make
                   {:roots [{:id :root
                             :label "Root"}
                            {:id :other
                             :label "Other"}]
                    :style {:width :fill :height 60}
                    :row-height 18})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();
  session.update_mode();

  EXPECT_FALSE(layout_active_mode(runtime, session));
}

TEST_F(ScrollPaneTest, scroll_pane_offsets_content_inside_clipped_viewport)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50
                            :max-width 50
                            :height 40
                            :max-height 40}
                    :content-size {:w 100 :h 80}
                    :offset {:x 10 :y 20}
                    :children [{:mode 'content-mode
                                :style {:width 100 :height 80}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 2u);

  auto row = pane->children[0];
  auto footer = pane->children[1];
  ASSERT_NE(row, nullptr);
  ASSERT_NE(footer, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(vertical_scrollbar, nullptr);
  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_NE(content, nullptr);

  EXPECT_EQ(viewport->bounds.x, 0);
  EXPECT_EQ(viewport->bounds.y, 0);
  EXPECT_EQ(viewport->bounds.w, 36);
  EXPECT_EQ(viewport->bounds.h, 26);
  EXPECT_EQ(vertical_scrollbar->bounds.x, 36);
  EXPECT_EQ(vertical_scrollbar->bounds.w, 14);
  EXPECT_EQ(footer->bounds.y, 26);
  EXPECT_EQ(footer->bounds.h, 14);

  ASSERT_TRUE(viewport->effective_style.clip.has_value());
  EXPECT_TRUE(*viewport->effective_style.clip);
  EXPECT_EQ(content->bounds.x, -10);
  EXPECT_EQ(content->bounds.y, -20);
  EXPECT_EQ(content->bounds.w, 100);
  EXPECT_EQ(content->bounds.h, 80);
}

TEST_F(ScrollPaneTest, scroll_pane_make_applies_class_to_root_pane)
{
  runtime.eval(R"(
    (pixils/deftheme scroll-pane-class-theme
      {:styles {:inventory-scroll-pane
                {:background {:r 12 :g 34 :b 56 :a 255}}}})

    (pixils/defmode root-mode
      {:theme 'scroll-pane-class-theme
       :children [(pixils.ui.scroll-pane/make
                   {:class :inventory-scroll-pane
                    :style {:width 50 :height 40}
                    :content-size {:w 100 :h 80}
                    :children []})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_TRUE(pane->effective_style.background.has_value());
  ASSERT_TRUE(pane->effective_style.background->color.has_value());
  EXPECT_EQ(*pane->effective_style.background->color,
            (Pixils::Color{12, 34, 56, 255}));
}

TEST_F(ScrollPaneTest, scroll_pane_clips_translucent_absolute_child_to_viewport)
{
  runtime.eval(R"(
    (pixils/defmode clipped-panel
      {:style {:position :absolute
               :left 0
               :top 80
               :width 20
               :height 30
               :opacity 0.5
               :background {:r 200 :g 0 :b 0}}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50
                            :max-width 50
                            :height 40
                            :max-height 40}
                    :content-size {:w 100 :h 100}
                    :offset {:x 0 :y 50}
                    :scroll-x? false
                    :children [{:mode 'clipped-panel}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  ASSERT_NE(viewport, nullptr);
  ASSERT_EQ(viewport->bounds.h, 40);
  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_NE(content, nullptr);
  ASSERT_EQ(content->children.size(), 1u);
  auto child = content->children[0];
  ASSERT_NE(child, nullptr);
  EXPECT_EQ(child->bounds.y, 30);
  EXPECT_EQ(child->bounds.h, 30);

  auto& ops = render_target()->render_ops;
  EXPECT_FALSE(has_render_copy_with_sub_fill_rect(ops,
                                                 SDL_Rect{0, 30, 20, 30},
                                                 SDL_Rect{0, 0, 20, 30}));
  EXPECT_TRUE(has_render_copy_with_sub_fill_rect(ops,
                                                SDL_Rect{0, 30, 20, 30},
                                                SDL_Rect{0, 0, 20, 10}));
}

TEST_F(ScrollPaneTest, scroll_pane_clips_absolute_child_background_image_to_viewport)
{
  SDL3Mock::prepared_surfaces["./icon.png"] = {20, 30};
  runtime.eval(R"(
    (pixils/defbundle sprites {:images {:icon "icon.png"}})
    (pixils/defmode image-panel
      {:style {:position :absolute
               :left 0
               :top 80
               :width 20
               :height 30
               :background {:image :sprites/icon
                            :fit :fill}}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 40}
                    :content-size {:w 100 :h 100}
                    :offset {:x 0 :y 50}
                    :scroll-x? false
                    :scroll-y? false
                    :children [{:mode 'image-panel}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  auto& ops = render_target()->render_ops;
  EXPECT_FALSE(has_render_copy_rect(ops, SDL_Rect{0, 30, 20, 30}));
  EXPECT_TRUE(has_render_copy_rect(ops, SDL_Rect{0, 30, 20, 10}));
}

TEST_F(ScrollPaneTest, scroll_pane_skips_fully_scrolled_out_background_image)
{
  SDL3Mock::prepared_surfaces["./icon.png"] = {20, 30};
  runtime.eval(R"(
    (pixils/defbundle sprites {:images {:icon "icon.png"}})
    (pixils/defmode image-panel
      {:style {:position :absolute
               :left 0
               :top 100
               :width 20
               :height 30
               :background {:image :sprites/icon
                            :fit :fill}}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 40}
                    :content-size {:w 100 :h 140}
                    :offset {:x 0 :y 50}
                    :scroll-x? false
                    :scroll-y? false
                    :children [{:mode 'image-panel}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  auto& ops = render_target()->render_ops;
  EXPECT_FALSE(has_render_copy_rect(ops, SDL_Rect{0, 50, 20, 30}));
  EXPECT_FALSE(has_render_copy_rect(ops, SDL_Rect{0, 0, 20, 30}));
}

TEST_F(ScrollPaneTest, mouse_wheel_scrolls_vertical_scroll_pane_under_cursor)
{
  runtime.eval(R"(
    (pixils/defmode content-mode
      {:style {:width 100 :height 200}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 100 :height 80}
                    :content-size {:w 100 :h 200}
                    :scroll-x? false
                    :step 10
                    :children [{:mode 'content-mode}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  EXPECT_EQ(offset_y(pane), 0);

  input().mouse_wheel({20, 20}, 0.0f, -2.0f);
  update_cycle();

  EXPECT_EQ(offset_y(pane), 20);
}

TEST_F(ScrollPaneTest, mouse_wheel_bubbles_to_scroll_pane_when_child_does_not_handle_it)
{
  runtime.eval(R"(
    (pixils/defmode passive-content
      {:style {:width 100 :height 200}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 100 :height 80}
                    :content-size {:w 100 :h 200}
                    :scroll-x? false
                    :step 12
                    :children [{:mode 'passive-content}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  input().mouse_wheel({20, 20}, 0.0f, -1.0f);
  update_cycle();

  EXPECT_EQ(offset_y(pane), 12);
}

TEST_F(ScrollPaneTest, child_mouse_wheel_handler_can_stop_scroll_pane_wheel_scroll)
{
  runtime.eval(R"(
    (pixils/defmode wheel-content
      {:style {:width 100 :height 200}
       :init (fn [state ctx] {:wheel-count 0})
       :on-mouse-wheel (fn [state event ctx]
                         (do
                           (pixils.ui/stop-propagation! event)
                           (assoc state :wheel-count (+ (:wheel-count state) 1))))})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 100 :height 80}
                    :content-size {:w 100 :h 200}
                    :scroll-x? false
                    :step 10
                    :children [{:mode 'wheel-content}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  input().mouse_wheel({20, 20}, 0.0f, -1.0f);
  update_cycle();

  EXPECT_EQ(offset_y(pane), 0);
}

TEST_F(ScrollPaneTest, wheel_bubbles_to_parent_scroll_pane_when_inner_pane_cannot_scroll)
{
  runtime.eval(R"(
    (pixils/defmode inner-content
      {:style {:width 80 :height 40}})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 100 :height 80}
                    :content-size {:w 100 :h 200}
                    :scroll-x? false
                    :step 15
                    :children [(pixils.ui.scroll-pane/make
                                {:style {:width 80 :height 40}
                                 :content-size {:w 80 :h 40}
                                 :scroll-x? false
                                 :step 15
                                 :children [{:mode 'inner-content}]})]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  auto outer = session.active_mode->children[0];
  ASSERT_NE(outer, nullptr);

  input().mouse_wheel({20, 20}, 0.0f, -1.0f);
  update_cycle();

  EXPECT_EQ(offset_y(outer), 15);
}

TEST_F(ScrollPaneTest, scroll_pane_without_horizontal_scroll_uses_content_width)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:height 40}
                    :content-size {:w 100 :h 80}
                    :scroll-x? false
                    :children [{:mode 'content-mode
                                :style {:width 100 :height 80}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 1u);

  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(vertical_scrollbar, nullptr);

  EXPECT_EQ(pane->bounds.w, 114);
  EXPECT_EQ(viewport->bounds.w, 100);
  EXPECT_EQ(vertical_scrollbar->bounds.x, 100);
  EXPECT_EQ(vertical_scrollbar->bounds.w, 14);
}

TEST_F(ScrollPaneTest, scroll_pane_fill_width_contributes_content_width_to_auto_parent)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defcomponent auto-panel
      {:style {:height 40
               :layout {:direction :column}}
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width :fill
                            :height 40}
                    :content-size {:w 100 :h 80}
                    :scroll-x? false
                    :children [{:mode 'content-mode
                                :style {:width 100 :height 80}}]})]})
    (pixils/defmode root-mode
      {:children [{:mode 'auto-panel}]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto panel = session.active_mode->children[0];
  ASSERT_NE(panel, nullptr);
  EXPECT_EQ(panel->bounds.w, 114);

  ASSERT_EQ(panel->children.size(), 1u);
  auto pane = panel->children[0];
  ASSERT_NE(pane, nullptr);
  EXPECT_EQ(pane->bounds.w, 114);
}

TEST_F(ScrollPaneTest, scroll_pane_without_content_size_keeps_fill_width_viewport)
{
  runtime.eval(R"(
    (pixils/defcomponent message-area
      {:class :ui/panel
       :style {:width :fill
               :height :fill}
       :children [{:mode 'ui/text
                   :state {:value "one\ntwo"}}]})

    (pixils/defcomponent info-box
      {:class :ui/panel
       :style {:width 200
               :height :fill}
       :children [{:mode 'ui/text
                   :state {:value "info"}}]})

    (pixils/defcomponent status-area
      {:style {:layout {:direction :row}
               :height 150
               :width :fill}
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width :fill
                            :height :fill}
                    :scroll-x? false
                    :children [{:mode 'message-area}]})
                  {:mode 'info-box}]})

    (pixils/defmode root-mode
      {:children [{:mode 'status-area}]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  auto status = session.active_mode->children[0];
  ASSERT_NE(status, nullptr);
  ASSERT_EQ(status->children.size(), 2u);

  auto pane = status->children[0];
  auto info = status->children[1];
  ASSERT_NE(pane, nullptr);
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(pane->bounds.w, 120);
  EXPECT_EQ(info->bounds.x, 120);
  EXPECT_EQ(info->bounds.w, 200);

  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(vertical_scrollbar, nullptr);
  EXPECT_GT(viewport->bounds.w, 0);
  EXPECT_EQ(vertical_scrollbar->bounds.x, viewport->bounds.w);

  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_EQ(content->children.size(), 1u);
  auto message = content->children[0];
  ASSERT_NE(message, nullptr);
  EXPECT_GT(message->bounds.w, 0);
}

TEST_F(ScrollPaneTest, scroll_pane_measures_runtime_content_growth)
{
  runtime.eval(R"(
    (pixils/defcomponent growing-content
      {:content-size (fn [state ctx] {:w 100 :h (:height state)})})

    (pixils/defmode root-mode
      {:init (fn [state ctx] {:content-state {:height 20} :grown? false})
       :update (fn [state ctx]
                 (if (:grown? state)
                   state
                   (assoc state :content-state {:height 200} :grown? true)))
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 80}
                    :scroll-x? false
                    :scroll-y? :auto
                    :state {:content-state (pixils.ui/bind-state :content-state)}
                    :children [{:mode 'growing-content
                                :state {:height (pixils.ui/bind-state :height)}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  session.update_mode();
  session.render_mode();

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  auto content_size =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("content-size"));
  ASSERT_NE(content_size, nullptr);
  auto content_height = Roo::Dict::get_property(content_size, Roo::keyword("h"));
  ASSERT_NE(content_height, nullptr);
  EXPECT_EQ(content_height->num().get_int(), 200);

  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto scrollbar = row->children[1];
  ASSERT_NE(scrollbar, nullptr);
  ASSERT_EQ(scrollbar->children.size(), 3u);
  auto track = scrollbar->children[1];
  ASSERT_NE(track, nullptr);
  ASSERT_EQ(track->children.size(), 1u);
  auto handle = track->children[0];
  ASSERT_NE(handle, nullptr);
  EXPECT_LT(handle->bounds.h, track->bounds.h);
}

TEST_F(ScrollPaneTest, scroll_pane_preserves_runtime_content_replacement_when_auto_scrollbar_appears)
{
  runtime.eval(R"(
    (pixils/defmode row-item
      {:style {:width :fill :height 18}})

    (defun row-column [row-count]
      {:id "rows"
       :style {:width :fill}
       :children (dotimes [index row-count]
                   {:mode 'row-item})})

    (pixils/defcomponent dynamic-row-list
      {:style {:width :fill}
       :init (fn [state ctx]
               {:row-count 8 :rendered-row-count 0})
       :update (fn [state ctx]
                 (let [row-count (:row-count state)]
                   (when (not= row-count (:rendered-row-count state))
                     (pixils.ui/replace-child! (:view ctx)
                                               "rows"
                                               (row-column row-count)))
                   (assoc state :rendered-row-count row-count)))
       :children [(row-column 0)]})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 80 :height 60}
                    :scroll-x? false
                    :scroll-y? :auto
                    :children [{:mode 'dynamic-row-list}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  auto content_size =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("content-size"));
  ASSERT_NE(content_size, nullptr);
  auto content_height = Roo::Dict::get_property(content_size, Roo::keyword("h"));
  ASSERT_NE(content_height, nullptr);
  EXPECT_EQ(content_height->num().get_int(), 144);

  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_GE(row->children.size(), 1u);
  auto viewport = row->children[0];
  ASSERT_NE(viewport, nullptr);
  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_NE(content, nullptr);
  ASSERT_EQ(content->children.size(), 1u);
  auto row_list = content->children[0];
  ASSERT_NE(row_list, nullptr);
  ASSERT_EQ(row_list->children.size(), 1u);
  auto rows = row_list->children[0];
  ASSERT_NE(rows, nullptr);
  EXPECT_EQ(rows->children.size(), 8u);
}

TEST_F(ScrollPaneTest, scroll_pane_content_accepts_runtime_child_appends_from_parent_update)
{
  runtime.eval(R"(
    (pixils/defmode appended-row
      {:style {:width 80 :height 18}})

    (pixils/defmode root-mode
      {:init (fn [state ctx] {:next-row 0})
       :update (fn [state ctx]
                 (if (>= (:next-row state) 3)
                   state
                   (let [pane (head (pixils.ui/children ctx))
                         row (head (pixils.ui/children pane))
                         viewport (head (pixils.ui/children row))
                         content (head (pixils.ui/children viewport))]
                     (pixils.ui/append-child! content
                                              {:mode 'appended-row
                                               :id (str "runtime-row-"
                                                        (:next-row state))})
                     (assoc state :next-row (+ (:next-row state) 1)))))
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 80 :height 40}
                    :scroll-x? false
                    :scroll-y? :auto
                    :children []})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  update_cycle();
  update_cycle();
  update_cycle();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_GE(row->children.size(), 1u);
  auto viewport = row->children[0];
  ASSERT_NE(viewport, nullptr);
  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_NE(content, nullptr);
  ASSERT_EQ(content->children.size(), 3u);
  for (size_t index = 0; index < content->children.size(); index++)
  {
    auto appended = content->children[index];
    ASSERT_NE(appended, nullptr);
    EXPECT_EQ(appended->id, "runtime-row-" + std::to_string(index));
    EXPECT_EQ(appended->definition->name, "appended-row");
  }
}

TEST_F(ScrollPaneTest, scroll_pane_child_component_accepts_runtime_child_appends)
{
  runtime.eval(R"(
    (pixils/defmode appended-row
      {:style {:width 80 :height 18}})

    (pixils/defcomponent dynamic-list
      {:style {:width :fill
               :height :shrink}
       :init (fn [state ctx] {:appended? false})
       :update (fn [state ctx]
                 (if (:appended? state)
                   state
                   (do
                     (pixils.ui/append-child! (:view ctx)
                                              {:mode 'appended-row
                                               :id "runtime-row"})
                     (assoc state :appended? true))))})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 80 :height 40}
                    :scroll-x? false
                    :scroll-y? :auto
                    :children [{:mode 'dynamic-list}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  update_cycle();
  session.render_mode();

  auto pane = session.active_mode->children[0];
  auto content = pane->children[0]->children[0]->children[0];
  ASSERT_EQ(content->children.size(), 1u);
  auto list = content->children[0];
  ASSERT_NE(list, nullptr);
  ASSERT_EQ(list->children.size(), 1u);
  EXPECT_EQ(list->children[0]->id, "runtime-row");
  EXPECT_EQ(list->children[0]->definition->name, "appended-row");
}

TEST_F(ScrollPaneTest, auto_scrollbar_is_present_on_first_render_from_measured_content)
{
  runtime.eval(R"(
    (pixils/defcomponent tall-content
      {:content-size (fn [state ctx] {:w 100 :h 120})})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50
                            :max-width 50
                            :height 60
                            :max-height 60}
                    :scroll-x? false
                    :scroll-y? :auto
                    :children [{:mode 'tall-content}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  auto content_size =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("content-size"));
  ASSERT_NE(content_size, nullptr);
  auto content_height = Roo::Dict::get_property(content_size, Roo::keyword("h"));
  ASSERT_NE(content_height, nullptr);
  EXPECT_EQ(content_height->num().get_int(), 120);
  auto effective_scroll_y =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("effective-scroll-y?"));
  ASSERT_NE(effective_scroll_y, nullptr);
  EXPECT_EQ(effective_scroll_y->to_string(), "true");

  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  auto scrollbar = row->children[1];
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(scrollbar, nullptr);
  EXPECT_EQ(viewport->bounds.w, 36);
  EXPECT_EQ(scrollbar->bounds.x, 36);
  EXPECT_EQ(scrollbar->bounds.w, 14);
}

TEST_F(ScrollPaneTest, scroll_pane_auto_scrolls_to_bottom_when_content_height_grows)
{
  runtime.eval(R"(
    (pixils/defcomponent growing-content
      {:content-size (fn [state ctx] {:w 100 :h (:height state)})})

    (pixils/defmode root-mode
      {:init (fn [state ctx] {:content-state {:height 20} :grown? false})
       :update (fn [state ctx]
                 (if (:grown? state)
                   state
                   (assoc state :content-state {:height 200} :grown? true)))
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 80}
                    :scroll-x? false
                    :scroll-y? :auto
                    :auto-scroll-y :bottom
                    :state {:content-state (pixils.ui/bind-state :content-state)}
                    :children [{:mode 'growing-content
                                :state {:height (pixils.ui/bind-state :height)}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  session.update_mode();
  session.render_mode();

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  auto offset = Roo::Dict::get_property(pane->ui_state, Roo::keyword("offset"));
  ASSERT_NE(offset, nullptr);
  auto y = Roo::Dict::get_property(offset, Roo::keyword("y"));
  ASSERT_NE(y, nullptr);
  EXPECT_EQ(y->num().get_int(), 120);
}

TEST_F(ScrollPaneTest, scroll_pane_auto_measures_padded_wrapping_content_height)
{
  SDL3Mock::prepared_surfaces["./font.png"] = {16, 12};
  runtime.eval(R"(
    (pixils/defbundle fonts {:images {:atlas "font.png"}})
    (pixils/deffont test-font
      {:type :bitmap
       :resource :fonts/atlas
       :glyphs {"A" {:x 0 :y 0 :w 4 :h 7}
                " " {:x 4 :y 0 :w 1 :h 7}}})
    (pixils/defcomponent message-area
      {:class :ui/panel
       :style {:width :fill
               :height :shrink
               :padding 8}
       :children [{:mode 'ui/text
                   :style {:width :fill
                           :text {:font :font/test-font}}
                   :state {:value "AA AA AA AA AA AA AA AA AA AA AA AA AA AA AA AA"}}]})

    (pixils/defmode root-mode
      {:children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 50}
                    :scroll-x? false
                    :scroll-y? :auto
                    :children [{:mode 'message-area}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  session.update_mode();
  session.render_mode();

  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);

  auto content_size =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("content-size"));
  ASSERT_NE(content_size, nullptr);
  auto content_height = Roo::Dict::get_property(content_size, Roo::keyword("h"));
  ASSERT_NE(content_height, nullptr);
  EXPECT_GT(content_height->num().get_int(), 50);

  ASSERT_EQ(pane->children.size(), 1u);
  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);
  auto viewport = row->children[0];
  ASSERT_NE(viewport, nullptr);
  ASSERT_EQ(viewport->children.size(), 1u);
  auto content = viewport->children[0];
  ASSERT_NE(content, nullptr);
  ASSERT_EQ(content->children.size(), 1u);
  auto message = content->children[0];
  ASSERT_NE(message, nullptr);
  ASSERT_EQ(message->children.size(), 1u);
  auto text = message->children[0];
  ASSERT_NE(text, nullptr);

  EXPECT_GT(content->bounds.h, viewport->bounds.h);
  EXPECT_GT(message->bounds.h, viewport->bounds.h);
  EXPECT_GE(message->bounds.h, text->bounds.h + 16);
}

TEST_F(ScrollPaneTest, scroll_pane_keeps_explicit_content_size_when_child_grows)
{
  runtime.eval(R"(
    (pixils/defcomponent growing-content
      {:content-size (fn [state ctx] {:w 100 :h (:height state)})})

    (pixils/defmode root-mode
      {:init (fn [state ctx] {:content-state {:height 20} :grown? false})
       :update (fn [state ctx]
                 (if (:grown? state)
                   state
                   (assoc state :content-state {:height 200} :grown? true)))
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 50 :height 80}
                    :content-size {:w 100 :h 80}
                    :scroll-x? false
                    :state {:content-state (pixils.ui/bind-state :content-state)}
                    :children [{:mode 'growing-content
                                :state {:height (pixils.ui/bind-state :height)}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  session.update_mode();
  session.render_mode();

  session.update_mode();
  session.render_mode();

  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  auto content_size =
    Roo::Dict::get_property(pane->ui_state, Roo::keyword("content-size"));
  ASSERT_NE(content_size, nullptr);
  auto content_height = Roo::Dict::get_property(content_size, Roo::keyword("h"));
  ASSERT_NE(content_height, nullptr);
  EXPECT_EQ(content_height->num().get_int(), 80);
}

TEST_F(ScrollPaneTest, windows_3_scroll_pane_uses_theme_scrollbar_size)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defmode root-mode
      {:theme 'pixils/windows-3
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 50
                            :max-width 50
                            :height 40
                            :max-height 40}
                    :content-size {:w 100 :h 80}
                    :children [{:mode 'content-mode
                                :style {:width 100 :height 80}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 2u);

  auto row = pane->children[0];
  auto footer = pane->children[1];
  ASSERT_NE(row, nullptr);
  ASSERT_NE(footer, nullptr);
  ASSERT_EQ(row->children.size(), 2u);

  auto viewport = row->children[0];
  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(vertical_scrollbar, nullptr);
  ASSERT_EQ(vertical_scrollbar->children.size(), 3u);

  EXPECT_EQ(viewport->bounds.w, 33);
  EXPECT_EQ(vertical_scrollbar->bounds.x, 33);
  EXPECT_EQ(vertical_scrollbar->bounds.w, 17);
  EXPECT_EQ(footer->bounds.y, 23);
  EXPECT_EQ(footer->bounds.h, 17);

  auto vertical_start_button = vertical_scrollbar->children[0];
  ASSERT_NE(vertical_start_button, nullptr);
  EXPECT_EQ(vertical_start_button->bounds.w, 15);
  EXPECT_LT(vertical_start_button->bounds.h, 15);
  EXPECT_EQ(vertical_start_button->effective_style.content_rect(vertical_start_button->bounds).w,
            12);
  EXPECT_LE(vertical_start_button->bounds.y + vertical_start_button->bounds.h,
            vertical_scrollbar->bounds.y + vertical_scrollbar->bounds.h);
}

TEST_F(ScrollPaneTest, windows_3_scroll_pane_uses_fixed_vertical_scrollbar_handle)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defmode root-mode
      {:theme 'pixils/windows-3
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 80 :height 120}
                    :content-size {:w 80 :h 300}
                    :scroll-x? false
                    :children [{:mode 'content-mode
                                :style {:width 80 :height 300}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.update_mode();
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 1u);

  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);

  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(vertical_scrollbar, nullptr);
  ASSERT_EQ(vertical_scrollbar->children.size(), 3u);

  auto track = vertical_scrollbar->children[1];
  ASSERT_NE(track, nullptr);
  ASSERT_EQ(track->children.size(), 1u);

  auto handle = track->children[0];
  ASSERT_NE(handle, nullptr);
  EXPECT_GT(track->bounds.h, 15);
  EXPECT_EQ(handle->bounds.h, 15);
  EXPECT_EQ(handle->bounds.w, track->bounds.w);
  EXPECT_LT(handle->bounds.h, track->bounds.h);
}

TEST_F(ScrollPaneTest,
       windows_3_scroll_pane_scrollbar_handle_cross_size_is_stable_on_first_render)
{
  runtime.eval(R"(
    (pixils/defmode content-mode {})
    (pixils/defmode root-mode
      {:theme 'pixils/windows-3
       :children [(pixils.ui.scroll-pane/make
                   {:style {:width 80 :height 120}
                    :content-size {:w 80 :h 300}
                    :scroll-x? false
                    :children [{:mode 'content-mode
                                :style {:width 80 :height 300}}]})]})
  )");

  session.push_mode("root-mode", Roo::Constant::NIL);
  session.render_mode();

  ASSERT_NE(session.active_mode, nullptr);
  ASSERT_EQ(session.active_mode->children.size(), 1u);
  auto pane = session.active_mode->children[0];
  ASSERT_NE(pane, nullptr);
  ASSERT_EQ(pane->children.size(), 1u);

  auto row = pane->children[0];
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->children.size(), 2u);

  auto vertical_scrollbar = row->children[1];
  ASSERT_NE(vertical_scrollbar, nullptr);
  ASSERT_EQ(vertical_scrollbar->children.size(), 3u);

  auto track = vertical_scrollbar->children[1];
  ASSERT_NE(track, nullptr);
  ASSERT_EQ(track->children.size(), 1u);

  auto handle = track->children[0];
  ASSERT_NE(handle, nullptr);
  EXPECT_EQ(handle->bounds.w, track->bounds.w);
  EXPECT_EQ(handle->bounds.h, 15);
}
