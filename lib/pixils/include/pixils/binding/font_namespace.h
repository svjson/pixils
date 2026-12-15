#ifndef PIXILS__FONT_NAMESPACE_H
#define PIXILS__FONT_NAMESPACE_H

#include <roo/exec.h>
#include <roo/namespace.h>
#include <roo/runtime/value.h>
#include <string>

namespace Pixils::Script
{
  /** Convert a Roo font definition and create its native registry entry. */
  void create_font(Roo::Context& ctx,
                   const std::string& name,
                   const Roo::sptr_val& definition);

  inline constexpr std::string_view NS__PIXILS__FONT = "pixils.font";

  namespace Function
  {
    /**
     * Create or replace a named font at runtime.
     *
     * Accepts the same definition map as pixils/deffont. Bitmap atlas images
     * are resolved from the current resource bundle on each text operation.
     * An absent image makes the font unavailable until the image is restored.
     *
     * (pixils.font/create! :font/dialogue
     *   {:type :bitmap :resource :assets/atlas
     *    :glyphs {"A" {:x 0 :y 0 :w 8 :h 8}}})
     *
     * @return The supplied font keyword.
     */
    FUNC(CreateFontBang, create_font);

    /**
     * Remove a named font definition.
     *
     * Explicit text calls using the removed font draw nothing. Omitting the
     * font option still uses the default console font.
     *
     * @return The supplied font keyword.
     */
    FUNC(RemoveFontBang, remove_font);
  } // namespace Function

  class FontNamespace : public Roo::Namespace
  {
   public:
    FontNamespace();
  };
} // namespace Pixils::Script

#endif /* PIXILS__FONT_NAMESPACE_H */
