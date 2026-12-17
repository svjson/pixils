#include "pixils/binding/font_namespace.h"

#include <pixils/asset/embedded_assets.h>
#include <pixils/asset/registry.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/rect_namespace.h>
#include <pixils/context.h>
#include <pixils/font_registry.h>

#include <algorithm>
#include <map>
#include <roo/context.h>
#include <roo/exception.h>
#include <roo/exec.h>
#include <roo/host/schema.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

namespace Pixils::Script
{
  void create_font(Roo::Context& ctx,
                   const std::string& font_name,
                   const Roo::sptr_val& font_def_map)
  {
    static Roo::MapSchema font_map_schema({},
                                          {{"type", &Roo::Type::KEYWORD},
                                           {"resource", &Roo::Type::KEYWORD},
                                           {"size", &Roo::Type::NUMBER},
                                           {"spacing", &Roo::Type::NUMBER},
                                           {"line-height", &Roo::Type::NUMBER},
                                           {"baseline", &Roo::Type::NUMBER},
                                           {"styles", &Roo::Type::MAP},
                                           {"glyphs", &Roo::Type::MAP}});

    auto opts = font_map_schema.bind(ctx, *font_def_map);
    auto type = opts.str("type", "bitmap");
    if (type != "bitmap" && type != "ttf")
    {
      throw Roo::InvocationException("Invalid font type: " + type);
    }
    auto resource_key = opts.val("resource");
    if (resource_key->type != Roo::Value::Type::KEYWORD)
    {
      throw Roo::TypeError("Invalid resource key: " + resource_key->to_string());
    }
    int spacing = opts.i32("spacing", 1);
    int line_height = opts.i32("line-height", 0);
    Text::FontDefinition font_definition;
    const bool has_explicit_baseline = opts.contains("baseline");
    font_definition.baseline = opts.i32("baseline", 0);

    if (opts.contains("styles"))
    {
      auto styles_value = opts.val("styles");
      if (styles_value->type != Roo::Value::Type::MAP)
      {
        throw Roo::TypeError("Font :styles must be a map");
      }

      auto underline_value =
        Roo::Dict::get_property(styles_value, Roo::keyword("underline"));
      if (underline_value && underline_value->type != Roo::Value::Type::NIL)
      {
        if (underline_value->type != Roo::Value::Type::MAP)
        {
          throw Roo::TypeError("Font :styles :underline must be a map");
        }

        static Roo::MapSchema underline_schema(
          {},
          {{"offset", &Roo::Type::NUMBER}, {"thickness", &Roo::Type::NUMBER}});
        auto underline_opts = underline_schema.bind(ctx, *underline_value);
        font_definition.underline =
          Text::UnderlineMetrics{.offset = underline_opts.i32("offset", 0),
                                 .thickness = underline_opts.i32("thickness", 1)};
      }
    }

    RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));

    auto [bundle_key, resource_id] = resource_key->qual();

    if (type == "ttf")
    {
      int size = opts.i32("size", line_height > 0 ? line_height : 16);
      auto font_path = rc.asset_registry->get_font_path(bundle_key, resource_id);
      const Assets::EmbeddedAsset* embedded_font =
        font_path ? nullptr : rc.asset_registry->get_embedded_font(bundle_key, resource_id);
      if (!font_path && !embedded_font)
      {
        throw Roo::InvocationException("Unknown font resource: " +
                                       resource_key->to_string());
      }
      if (!rc.renderer)
      {
        return;
      }

      bool registered = font_path
                          ? rc.font_registry->register_ttf_font(font_name,
                                                                rc.renderer,
                                                                ctx.file_system(),
                                                                *font_path,
                                                                size,
                                                                font_definition,
                                                                spacing,
                                                                line_height,
                                                                !has_explicit_baseline)
                          : rc.font_registry->register_ttf_font_data(font_name,
                                                                     rc.renderer,
                                                                     embedded_font->data,
                                                                     embedded_font->size,
                                                                     size,
                                                                     font_definition,
                                                                     spacing,
                                                                     line_height,
                                                                     !has_explicit_baseline);
      if (!registered)
      {
        throw Roo::InvocationException("Could not load TTF font: " +
                                       resource_key->to_string());
      }

      return;
    }

    std::map<char32_t, SDL_Rect> glyph_map;
    auto glyphs = opts.val("glyphs");
    if (glyphs->type == Roo::Value::Type::MAP)
    {
      for (auto& ch : Roo::Dict::keys(*glyphs))
      {
        char32_t glyph_char;
        switch (ch->type)
        {
        case Roo::Value::Type::CHAR:
          glyph_char = ch->ch();
          break;
        case Roo::Value::Type::STRING:
        case Roo::Value::Type::KEYWORD:
        case Roo::Value::Type::SYMBOL:
        {
          std::string ch_val = ch->str();
          if (ch_val.size() != 1)
          {
            throw Roo::TypeError("Invalid font glyph: " + ch->to_string());
          }
          glyph_char = ch_val.at(0);
          break;
        }

        default:
          throw Roo::TypeError("Invalid font glyph: " + ch->to_string());
        }

        auto rect_val = Roo::Dict::get_property(glyphs, ch);
        auto glyphc = HostType::RECT.coerce(ctx, rect_val);

        if (!glyphc.success)
        {
          throw Roo::TypeError("Invalid source rect for glyph " + ch->to_string() + ": " +
                               rect_val->to_string());
        }

        glyph_map.emplace(glyph_char,
                          glyphc.result->adapter<RectAdapter>().get_object().to_SDL_rect());
      }
    }

    if (!has_explicit_baseline)
    {
      int inferred_height = line_height;
      for (const auto& [_, rect] : glyph_map)
      {
        inferred_height = std::max(inferred_height, rect.h);
      }
      font_definition.baseline = std::max(0, inferred_height - 1);
    }

    SDL_Texture* resource_texture = rc.asset_registry->get_image(bundle_key, resource_id);
    SDL_Texture* tint_texture = rc.asset_registry->get_tint_mask(bundle_key, resource_id);

    rc.font_registry->register_font(font_name,
                                    resource_texture,
                                    tint_texture,
                                    Text::FontMap(glyph_map),
                                    font_definition,
                                    spacing,
                                    line_height,
                                    bundle_key,
                                    resource_id);
  }

  namespace Function
  {
    FUNC_IMPL(CreateFontBang,
              SIG((FN_ARGS((&Roo::Type::KEYWORD), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&CreateFontBang::exec_create_font))));

    EXEC_BODY(CreateFontBang, exec_create_font)
    {
      const std::string name = args[0]->str();
      if (name.find('/') == std::string::npos)
      {
        throw Roo::TypeError("Font name must be qualified: " + args[0]->to_string());
      }
      Pixils::Script::create_font(ctx, name, args[1]);
      return args[0];
    }

    FUNC_IMPL(RemoveFontBang,
              SIG((FN_ARGS((&Roo::Type::KEYWORD)),
                   EXEC_DISPATCH(&RemoveFontBang::exec_remove_font))));

    EXEC_BODY(RemoveFontBang, exec_remove_font)
    {
      RenderContext& rc = Roo::obj<RenderContext>(*ctx.lookup(ID__PIXILS__RENDER_CONTEXT));
      rc.font_registry->remove_font(args[0]->str());
      return args[0];
    }
  } // namespace Function

  FontNamespace::FontNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__FONT))
  {
    values.emplace("create!", Function::CreateFontBang::make());
    values.emplace("remove!", Function::RemoveFontBang::make());
  }
} // namespace Pixils::Script
