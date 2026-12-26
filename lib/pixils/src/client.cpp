
#include "pixils/client.h"

#include <pixils/asset/registry.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/console.h>
#include <pixils/context.h>
#include <pixils/font_registry.h>
#include <pixils/frame_events.h>
#include <pixils/hook_context.h>
#include <pixils/keyboard.h>
#include <pixils/program.h>
#include <pixils/runtime/mode.h>
#include <pixils/runtime/view.h>
#include <pixils/sdl_render.h>
#include <pixils/virtual_gamepad.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <roo/host/object.h>
#include <roo/runtime.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <sstream>
#include <vector>

namespace Pixils
{
  using StatsClock = std::chrono::steady_clock;

  double elapsed_ms(StatsClock::time_point start, StatsClock::time_point end)
  {
    return std::chrono::duration<double, std::milli>(end - start).count();
  }

  Client::Client(Roo::Runtime& roo_runtime, RenderContext& ctx, bool init_mode)
    : roo(roo_runtime)
    , ctx(ctx)
    , hook_ctx{&this->events, &this->ctx}
    , session(roo_runtime,
              *ctx.asset_registry,
              ctx,
              {Pixils::Script::HookContextAdapter::make_ref(this->hook_ctx)})
  {
    session.hook_args.events = &this->events;
    ctx.asset_registry->use_file_system(roo_runtime.file_system());
    init_console();

    if (init_mode)
    {
      this->program = &Pixils::load_program(roo_runtime, session);
      virtual_gamepad = std::make_unique<VirtualGamepad>();
      int gamepad_count = 0;
      SDL_JoystickID* connected_gamepads = SDL_GetGamepads(&gamepad_count);
      for (int i = 0; i < gamepad_count; ++i)
        add_gamepad(connected_gamepads[i]);
      SDL_free(connected_gamepads);
      reconcile_virtual_gamepad();
      if (this->program->vsync && !SDL_GetHint(SDL_HINT_RENDER_VSYNC) &&
          !SDL_SetRenderVSync(ctx.renderer,
                              *this->program->vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED))
      {
        std::cerr << "Warning: Could not set VSync: " << SDL_GetError() << std::endl;
      }
      if (this->program->pointer_visible)
        SDL_ShowCursor();
      else
        SDL_HideCursor();
    }
  }

  Client::Client(Roo::Runtime& roo_runtime, RenderContext& ctx)
    : Client(roo_runtime, ctx, true)
  {
  }

  Client::Client(Roo::Runtime& roo_runtime, RenderContext& ctx, Runtime::Mode& root_mode)
    : Client(roo_runtime, ctx, false)
  {
    session.push_mode(root_mode.name, Roo::Constant::NIL);
  }

  Client::~Client()
  {
    for (auto& [_, gamepad] : gamepads)
    {
      if (gamepad.handle) SDL_CloseGamepad(gamepad.handle);
    }
    virtual_gamepad.reset();
    for (auto& [_, cursor] : cursor_cache)
    {
      if (cursor) SDL_DestroyCursor(cursor);
    }
    for (auto& [_, cursor] : image_cursor_cache)
    {
      if (cursor) SDL_DestroyCursor(cursor);
    }
  }

  void Client::init_console()
  {
    ctx.asset_registry->load_embedded_assets();

    SDL_Texture* console_font_texture =
      ctx.asset_registry->get_image("pixils", "console-font");
    SDL_Texture* console_font_tint =
      ctx.asset_registry->get_tint_mask("pixils", "console-font");

    ctx.font_registry->register_font("font/console",
                                     console_font_texture,
                                     console_font_tint,
                                     console_font_map);

    this->console = std::make_unique<ConsoleOverlay>(ctx, roo, console_font_texture);
    this->stats_text_renderer =
      std::make_unique<Text::Renderer>(console_font_texture, console_font_map, 1, 2, 10);
  }

  void Client::run()
  {
    this->ctx.prepare_application_frame(program->get_display());
    this->main_loop();
  }

  void Client::main_loop()
  {
    SDL_Event event;

    bool quit = false;
    bool error_state = false;

    [[maybe_unused]] long frame = 0;

    while (!quit)
    {
      auto frame_start = StatsClock::now();

      ctx.begin_frame(program->get_display());
      reconcile_virtual_gamepad();

      events.clear_transients();

      while (SDL_PollEvent(&event))
      {
        switch (event.type)
        {
        case SDL_EVENT_QUIT:
          quit = true;
          break;
        case SDL_EVENT_KEY_DOWN:
          handle_keydown(event.key);
          break;
        case SDL_EVENT_KEY_UP:
          handle_keyup(event.key);
          break;
        case SDL_EVENT_GAMEPAD_ADDED:
          add_gamepad(event.gdevice.which);
          reconcile_virtual_gamepad();
          break;
        case SDL_EVENT_GAMEPAD_REMOVED:
          remove_gamepad(event.gdevice.which);
          reconcile_virtual_gamepad();
          break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
          if (auto tool = bound_tool(gamepad_button_keyword(event.gbutton.button));
              tool != Tool::NONE)
            activate_tool(tool);
          else
            events.do_gamepad_button_down(gamepad_source(event.gbutton.which), event.gbutton);
          break;
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
          if (bound_tool(gamepad_button_keyword(event.gbutton.button)) == Tool::NONE)
            events.do_gamepad_button_up(gamepad_source(event.gbutton.which), event.gbutton);
          break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
          events.do_gamepad_axis_motion(gamepad_source(event.gaxis.which), event.gaxis);
          break;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
          if (virtual_gamepad && virtual_gamepad->active() &&
              event.tfinger.windowID == SDL_GetWindowID(ctx.window))
            virtual_gamepad->handle_touch(event.tfinger,
                                          ctx.window_rect.w,
                                          ctx.window_rect.h);
          break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
          if (virtual_gamepad && virtual_gamepad->active()) virtual_gamepad->release_all();
          break;
        case SDL_EVENT_MOUSE_MOTION:
        {
          if (virtual_gamepad && virtual_gamepad->active() &&
              event.motion.which == SDL_TOUCH_MOUSEID &&
              virtual_gamepad->consumes_touch_mouse(event.type,
                                                    event.motion.x,
                                                    event.motion.y,
                                                    ctx.window_rect.w,
                                                    ctx.window_rect.h))
            break;
          Point pos = ctx.window_to_buffer_point(program->get_display(),
                                                 event.motion.x,
                                                 event.motion.y);
          events.do_mouse_motion(pos.round_x(), pos.round_y());
          break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        {
          if (virtual_gamepad && virtual_gamepad->active() &&
              event.button.which == SDL_TOUCH_MOUSEID &&
              virtual_gamepad->consumes_touch_mouse(event.type,
                                                    event.button.x,
                                                    event.button.y,
                                                    ctx.window_rect.w,
                                                    ctx.window_rect.h))
            break;
          Point pos = ctx.window_to_buffer_point(program->get_display(),
                                                 event.button.x,
                                                 event.button.y);
          events.do_mouse_motion(pos.round_x(), pos.round_y());
          events.do_mouse_button_down(event.button);
          break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP:
        {
          if (virtual_gamepad && virtual_gamepad->active() &&
              event.button.which == SDL_TOUCH_MOUSEID &&
              virtual_gamepad->consumes_touch_mouse(event.type,
                                                    event.button.x,
                                                    event.button.y,
                                                    ctx.window_rect.w,
                                                    ctx.window_rect.h))
            break;
          Point pos = ctx.window_to_buffer_point(program->get_display(),
                                                 event.button.x,
                                                 event.button.y);
          events.do_mouse_motion(pos.round_x(), pos.round_y());
          events.do_mouse_button_up(event.button);
          break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
        {
          Point pos = ctx.window_to_buffer_point(program->get_display(),
                                                 event.wheel.mouse_x,
                                                 event.wheel.mouse_y);
          events.set_mouse_position(pos.round_x(), pos.round_y());
          events.do_mouse_wheel(event.wheel);
          break;
        }
        }
      }
      frame++;

      if (error_state)
      {
        ctx.flush_buffer(program->get_display());
      }
      else
      {
        try
        {
          ctx.prepare_application_frame(program->get_display());

          auto update_start = StatsClock::now();
          session.update_mode();
          if (session.process_messages())
          {
            session.update_mode();
          }
          auto update_end = StatsClock::now();
          update_cursor();
          auto render_start = StatsClock::now();
          session.render_mode();
          auto render_end = StatsClock::now();
          render_app_cursor();
          last_update_time_ms = elapsed_ms(update_start, update_end);
          last_render_time_ms = elapsed_ms(render_start, render_end);
        }
        catch (std::exception& e)
        {
          std::cout << "ERROR: " << e.what() << std::endl;
          error_state = true;
        }
      }

      ctx.flush_buffer(program->get_display());

      reconcile_virtual_gamepad();

      if (virtual_gamepad && virtual_gamepad->active())
      {
        ctx.set_render_target(nullptr);
        virtual_gamepad->render(ctx.renderer, ctx.window_rect.w, ctx.window_rect.h);
      }

      if (console->get_open_state() == ConsoleOverlay::State::OPEN ||
          console->get_open_state() == ConsoleOverlay::OPENING ||
          console->get_open_state() == ConsoleOverlay::State::CLOSING)
      {
        ctx.set_render_target(nullptr);
        console->set_window_size(
          {ctx.window_rect.x, ctx.window_rect.y, ctx.window_rect.w, ctx.window_rect.h});
        console->tick();
        console->render(ctx);
      }

      if (stats_overlay_visible)
      {
        ctx.set_render_target(nullptr);
        render_stats_overlay();
      }

      auto present_start = StatsClock::now();
      ctx.finalize_frame();
      last_present_time_ms = elapsed_ms(present_start, StatsClock::now());

      session.process_messages();
      quit = quit || session.quit_requested;

      auto pacing_start = StatsClock::now();
      if (program->target_frame_rate > 0)
      {
        auto frame_budget = std::chrono::duration<double>(1.0 / program->target_frame_rate);
        auto remaining = frame_budget - (pacing_start - frame_start);
        if (remaining > std::chrono::duration<double>::zero())
        {
          if (program->frame_wait == Program::FrameWait::SPIN)
          {
            auto deadline = frame_start + frame_budget;
            while (StatsClock::now() < deadline)
            {
              // Keep the thread runnable until the frame deadline.
            }
          }
          else
          {
            auto nanoseconds =
              std::chrono::duration_cast<std::chrono::nanoseconds>(remaining);
            SDL_DelayPrecise(static_cast<Uint64>(nanoseconds.count()));
          }
        }
      }
      last_pacing_wait_ms = elapsed_ms(pacing_start, StatsClock::now());

      last_frame_time_ms = elapsed_ms(frame_start, StatsClock::now());
      last_frame_rate = last_frame_time_ms > 0 ? 1000.0 / last_frame_time_ms : 0.0;
    }
  }

  void Client::render_stats_overlay()
  {
    if (!stats_text_renderer) return;

    auto fixed_line = [](const std::string& label, double value, int precision)
    {
      std::ostringstream out;
      out.setf(std::ios::fixed);
      out.precision(precision);
      out << label << " " << value;
      return out.str();
    };

    std::vector<std::string> lines;
    lines.push_back(fixed_line("FPS", last_frame_rate, 1));
    lines.push_back(std::string("Limit ") + (program->target_frame_rate > 0
                                               ? std::to_string(program->target_frame_rate)
                                               : std::string("-")));
    lines.push_back(fixed_line("Frame", last_frame_time_ms, 2) + " ms");
    lines.push_back(fixed_line("Update", last_update_time_ms, 2) + " ms");
    lines.push_back(fixed_line("Render", last_render_time_ms, 2) + " ms");
    lines.push_back(fixed_line("Present", last_present_time_ms, 2) + " ms");
    const char* frame_wait =
      program->frame_wait == Program::FrameWait::SPIN ? "spin" : "precise";
    lines.push_back(fixed_line("Wait", last_pacing_wait_ms, 1) + " ms (" + frame_wait + ")");

    const char* renderer_name = SDL_GetRendererName(ctx.renderer);
    lines.push_back(std::string("Renderer ") + (renderer_name ? renderer_name : "unknown"));

    int vsync = SDL_RENDERER_VSYNC_DISABLED;
    if (SDL_GetRenderVSync(ctx.renderer, &vsync))
      lines.push_back(std::string("VSync ") + std::to_string(vsync));
    else
      lines.push_back("VSync unknown");

    SDL_DisplayID display = SDL_GetDisplayForWindow(ctx.window);
    const SDL_DisplayMode* mode = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
    if (mode && mode->refresh_rate > 0)
      lines.push_back(fixed_line("Refresh", mode->refresh_rate, 1) + " Hz");
    else
      lines.push_back("Refresh unknown");

    int content_width = 0;
    int content_height = 0;
    std::vector<SDL_Rect> line_sizes;
    line_sizes.reserve(lines.size());
    for (const auto& line : lines)
    {
      SDL_Rect size = stats_text_renderer->get_rendered_size(ctx, line);
      line_sizes.push_back(size);
      content_width = std::max(content_width, size.w);
      content_height += size.h;
    }

    const int padding = 6;
    const int line_gap = 2;
    int width = content_width + padding * 2;
    SDL_Rect bounds = {
      std::max(8, ctx.window_rect.w - width - 8),
      8,
      width,
      content_height + static_cast<int>(lines.size() - 1) * line_gap + padding * 2};

    SDL_SetRenderDrawBlendMode(ctx.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ctx.renderer, 0x00, 0x00, 0x00, 0xa8);
    render_fill_rect(ctx.renderer, &bounds);

    const SDL_Color text_color = {0xff, 0xff, 0xff, 0xff};
    int y = bounds.y + padding;
    for (size_t i = 0; i < lines.size(); i++)
    {
      stats_text_renderer->render_text(ctx, lines[i], bounds.x + padding, y, text_color);
      y += line_sizes[i].h + line_gap;
    }
  }

  void Client::handle_keydown(SDL_KeyboardEvent& key_event)
  {
    if (auto tool = bound_tool(Keyboard::key_event_to_roo_key(key_event));
        tool != Tool::NONE)
    {
      if (!key_event.repeat) activate_tool(tool);
      return;
    }

    if (this->console->get_open_state() == ConsoleOverlay::State::OPEN ||
        this->console->get_open_state() == ConsoleOverlay::State::CLOSING)
      this->console->on_keydown(key_event);
    else
      events.do_key_down(key_event);
  }

  SDL_Cursor* Client::system_cursor(UI::SystemCursor cursor)
  {
    if (auto it = cursor_cache.find(cursor); it != cursor_cache.end())
    {
      return it->second;
    }

    SDL_SystemCursor sdl_cursor = SDL_SYSTEM_CURSOR_DEFAULT;
    switch (cursor)
    {
    case UI::SystemCursor::DEFAULT:
      sdl_cursor = SDL_SYSTEM_CURSOR_DEFAULT;
      break;
    case UI::SystemCursor::POINTER:
      sdl_cursor = SDL_SYSTEM_CURSOR_POINTER;
      break;
    case UI::SystemCursor::TEXT:
      sdl_cursor = SDL_SYSTEM_CURSOR_TEXT;
      break;
    case UI::SystemCursor::CROSSHAIR:
      sdl_cursor = SDL_SYSTEM_CURSOR_CROSSHAIR;
      break;
    case UI::SystemCursor::MOVE:
      sdl_cursor = SDL_SYSTEM_CURSOR_MOVE;
      break;
    case UI::SystemCursor::NOT_ALLOWED:
      sdl_cursor = SDL_SYSTEM_CURSOR_NOT_ALLOWED;
      break;
    case UI::SystemCursor::WAIT:
      sdl_cursor = SDL_SYSTEM_CURSOR_WAIT;
      break;
    case UI::SystemCursor::PROGRESS:
      sdl_cursor = SDL_SYSTEM_CURSOR_PROGRESS;
      break;
    case UI::SystemCursor::RESIZE_X:
      sdl_cursor = SDL_SYSTEM_CURSOR_EW_RESIZE;
      break;
    case UI::SystemCursor::RESIZE_Y:
      sdl_cursor = SDL_SYSTEM_CURSOR_NS_RESIZE;
      break;
    case UI::SystemCursor::RESIZE_NWSE:
      sdl_cursor = SDL_SYSTEM_CURSOR_NWSE_RESIZE;
      break;
    case UI::SystemCursor::RESIZE_NESW:
      sdl_cursor = SDL_SYSTEM_CURSOR_NESW_RESIZE;
      break;
    }

    SDL_Cursor* created = SDL_CreateSystemCursor(sdl_cursor);
    cursor_cache[cursor] = created;
    return created;
  }

  std::string image_cursor_key(const UI::ImageCursor& cursor)
  {
    std::ostringstream key;
    if (cursor.image)
    {
      key << cursor.image->first << "/" << cursor.image->second;
    }
    key << "|";
    if (cursor.source)
    {
      key << cursor.source->x << "," << cursor.source->y << "," << cursor.source->w << ","
          << cursor.source->h;
    }
    key << "|" << cursor.hotspot.round_x() << "," << cursor.hotspot.round_y() << "|"
        << cursor.scale;
    return key.str();
  }

  SDL_Cursor* Client::image_cursor(const UI::ImageCursor& cursor)
  {
    std::string key = image_cursor_key(cursor);
    if (auto it = image_cursor_cache.find(key); it != image_cursor_cache.end())
    {
      return it->second;
    }

    if (!cursor.image) return nullptr;

    SDL_Surface* source_surface =
      ctx.asset_registry->get_image_surface(cursor.image->first, cursor.image->second);
    if (!source_surface) return nullptr;

    SDL_Surface* formatted_source =
      SDL_ConvertSurface(source_surface, SDL_PIXELFORMAT_RGBA32);
    if (!formatted_source) return nullptr;

    SDL_Rect source_rect{0, 0, source_surface->w, source_surface->h};
    if (cursor.source)
    {
      source_rect = cursor.source->to_SDL_rect();
    }
    if (source_rect.w <= 0 || source_rect.h <= 0)
    {
      SDL_DestroySurface(formatted_source);
      return nullptr;
    }

    int scale = std::max(1, cursor.scale);
    SDL_Rect target_rect{0, 0, source_rect.w * scale, source_rect.h * scale};
    SDL_Surface* final_surface =
      SDL_CreateSurface(target_rect.w, target_rect.h, SDL_PIXELFORMAT_RGBA32);
    if (!final_surface)
    {
      SDL_DestroySurface(formatted_source);
      return nullptr;
    }

    SDL_SetSurfaceBlendMode(formatted_source, SDL_BLENDMODE_NONE);
    if (!SDL_BlitSurfaceScaled(formatted_source,
                               &source_rect,
                               final_surface,
                               &target_rect,
                               SDL_SCALEMODE_NEAREST))
    {
      SDL_DestroySurface(formatted_source);
      SDL_DestroySurface(final_surface);
      return nullptr;
    }

    int hot_x = std::clamp(cursor.hotspot.round_x() * scale, 0, target_rect.w - 1);
    int hot_y = std::clamp(cursor.hotspot.round_y() * scale, 0, target_rect.h - 1);
    SDL_Cursor* created = SDL_CreateColorCursor(final_surface, hot_x, hot_y);
    SDL_DestroySurface(formatted_source);
    SDL_DestroySurface(final_surface);

    image_cursor_cache[key] = created;
    return created;
  }

  SDL_Cursor* Client::resolved_cursor(const UI::CursorSpec& cursor)
  {
    switch (cursor.kind)
    {
    case UI::CursorSpec::Kind::SYSTEM:
      return system_cursor(cursor.system);
    case UI::CursorSpec::Kind::IMAGE:
      if (cursor.image.render_mode == UI::ImageCursor::RenderMode::APP)
      {
        return nullptr;
      }
      return image_cursor(cursor.image);
    case UI::CursorSpec::Kind::NAMED:
    {
      auto it = ctx.pointer_registry.find(cursor.name);
      if (it == ctx.pointer_registry.end()) return nullptr;
      if (it->second.render_mode == UI::ImageCursor::RenderMode::APP)
      {
        return nullptr;
      }
      return image_cursor(it->second);
    }
    }

    return nullptr;
  }

  std::optional<UI::ImageCursor> Client::app_rendered_cursor(
    const UI::CursorSpec& cursor) const
  {
    switch (cursor.kind)
    {
    case UI::CursorSpec::Kind::IMAGE:
      if (cursor.image.render_mode == UI::ImageCursor::RenderMode::APP)
      {
        return cursor.image;
      }
      return std::nullopt;
    case UI::CursorSpec::Kind::NAMED:
    {
      auto it = ctx.pointer_registry.find(cursor.name);
      if (it != ctx.pointer_registry.end() &&
          it->second.render_mode == UI::ImageCursor::RenderMode::APP)
      {
        return it->second;
      }
      return std::nullopt;
    }
    case UI::CursorSpec::Kind::SYSTEM:
      return std::nullopt;
    }

    return std::nullopt;
  }

  void Client::render_app_cursor()
  {
    if (!program || !program->pointer_visible || !active_cursor) return;

    auto cursor = app_rendered_cursor(*active_cursor);
    if (!cursor || !cursor->image) return;

    SDL_Texture* texture =
      ctx.asset_registry->get_image(cursor->image->first, cursor->image->second);
    if (!texture) return;

    SDL_Rect source_rect{0, 0, 0, 0};
    SDL_Rect* source_ptr = nullptr;
    if (cursor->source)
    {
      source_rect = cursor->source->to_SDL_rect();
      source_ptr = &source_rect;
    }
    else
    {
      float texture_w = 0.0f;
      float texture_h = 0.0f;
      SDL_GetTextureSize(texture, &texture_w, &texture_h);
      source_rect.w = static_cast<int>(texture_w);
      source_rect.h = static_cast<int>(texture_h);
      source_ptr = &source_rect;
    }
    if (source_rect.w <= 0 || source_rect.h <= 0) return;

    float mouse_x = 0.0f;
    float mouse_y = 0.0f;
    SDL_GetMouseState(&mouse_x, &mouse_y);
    Point mouse_pos = ctx.window_to_buffer_point(program->get_display(),
                                                 static_cast<int>(mouse_x),
                                                 static_cast<int>(mouse_y));
    Point snapped = mouse_pos.round();
    int scale = std::max(1, cursor->scale);
    SDL_FRect source{static_cast<float>(source_rect.x),
                     static_cast<float>(source_rect.y),
                     static_cast<float>(source_rect.w),
                     static_cast<float>(source_rect.h)};
    SDL_FRect dest{
      static_cast<float>(snapped.round_x() - (cursor->hotspot.round_x() * scale)),
      static_cast<float>(snapped.round_y() - (cursor->hotspot.round_y() * scale)),
      static_cast<float>(source_rect.w * scale),
      static_cast<float>(source_rect.h * scale)};

    ctx.set_render_target(ctx.buffer_texture);
    SDL_RenderTexture(ctx.renderer, texture, source_ptr ? &source : nullptr, &dest);
  }

  void Client::update_cursor()
  {
    if (!program || !program->pointer_visible)
    {
      SDL_HideCursor();
      active_cursor = std::nullopt;
      return;
    }

    auto next_cursor = UI::CursorSpec::system_cursor(UI::SystemCursor::DEFAULT);
    for (auto& weak_view : session.mouse_state.hovered_chain)
    {
      auto view = weak_view.lock();
      if (view && view->effective_style.cursor)
      {
        next_cursor = *view->effective_style.cursor;
        break;
      }
    }

    if (active_cursor && *active_cursor == next_cursor)
    {
      return;
    }

    if (app_rendered_cursor(next_cursor))
    {
      SDL_HideCursor();
      active_cursor = next_cursor;
      return;
    }

    SDL_ShowCursor();
    if (auto* cursor = resolved_cursor(next_cursor))
    {
      SDL_SetCursor(cursor);
      active_cursor = next_cursor;
      return;
    }

    if (auto* cursor = system_cursor(UI::SystemCursor::DEFAULT))
    {
      SDL_SetCursor(cursor);
      active_cursor = UI::CursorSpec::system_cursor(UI::SystemCursor::DEFAULT);
    }
  }

  void Client::handle_keyup(SDL_KeyboardEvent& key_event)
  {
    if (bound_tool(Keyboard::key_event_to_roo_key(key_event)) != Tool::NONE) return;
    events.do_key_up(key_event);
  }

  Client::Tool Client::bound_tool(const Roo::sptr_val& input) const
  {
    if (!program || !input || input->type != Roo::Value::Type::KEYWORD) return Tool::NONE;
    const auto& bindings = program->tool_bindings;
    if (bindings.console && input->str() == *bindings.console) return Tool::CONSOLE;
    if (bindings.frame_info && input->str() == *bindings.frame_info)
      return Tool::FRAME_INFO;
    return Tool::NONE;
  }

  void Client::activate_tool(Tool tool)
  {
    if (tool == Tool::CONSOLE)
    {
      if (console->get_open_state() == ConsoleOverlay::State::CLOSED ||
          console->get_open_state() == ConsoleOverlay::State::CLOSING)
        console->open();
      else
        console->close();
    }
    else if (tool == Tool::FRAME_INFO)
    {
      stats_overlay_visible = !stats_overlay_visible;
    }
  }

  void Client::add_gamepad(SDL_JoystickID instance_id)
  {
    if (gamepads.contains(instance_id)) return;
    gamepads.emplace(instance_id,
                     GamepadConnection{SDL_OpenGamepad(instance_id),
                                       Roo::Constant::NIL,
                                       SDL_IsJoystickVirtual(instance_id)});
  }

  void Client::remove_gamepad(SDL_JoystickID instance_id)
  {
    auto it = gamepads.find(instance_id);
    if (it == gamepads.end()) return;
    if (it->second.handle) SDL_CloseGamepad(it->second.handle);
    gamepads.erase(it);
  }

  Roo::sptr_val Client::gamepad_source(SDL_JoystickID instance_id)
  {
    add_gamepad(instance_id);
    auto& gamepad = gamepads.at(instance_id);
    if (gamepad.source->type == Roo::Value::Type::NIL)
    {
      gamepad.source = Roo::keyword("gamepad/" + std::to_string(next_gamepad_source++));
    }
    return gamepad.source;
  }

  bool Client::has_physical_gamepad() const
  {
    for (const auto& [_, gamepad] : gamepads)
    {
      if (gamepad.handle && !gamepad.virtual_device) return true;
    }
    return false;
  }

  void Client::reconcile_virtual_gamepad()
  {
    if (virtual_gamepad && program)
      virtual_gamepad->configure(program->virtual_gamepad, has_physical_gamepad());
  }
} // namespace Pixils
