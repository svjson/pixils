
#include <pixils/asset/embedded_assets.h>
#include <pixils/asset/loader.h>
#include <pixils/asset/registry.h>
#include <pixils/runtime/mode.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_mixer/SDL_mixer.h>
#include <algorithm>
#include <stdexcept>

namespace Pixils::Asset
{
  namespace
  {
    SDL_Texture* duplicate_texture(Loader& loader, SDL_Surface* source)
    {
      return source ? loader.create_texture(source) : nullptr;
    }

    void read_surface_rgba(SDL_Surface* surface,
                           int x,
                           int y,
                           Uint8& r,
                           Uint8& g,
                           Uint8& b,
                           Uint8& a)
    {
      if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a))
      {
        r = g = b = 0;
        a = 0xff;
      }
    }

    SDL_Texture* create_tint_mask_texture(Loader& loader, SDL_Surface* source)
    {
      if (!source) return nullptr;

      SDL_Surface* mask = SDL_CreateSurface(source->w, source->h, SDL_PIXELFORMAT_RGBA8888);
      if (!mask) return duplicate_texture(loader, source);

      if (!source->pixels || !mask->pixels || source->w <= 0 || source->h <= 0)
      {
        SDL_DestroySurface(mask);
        return duplicate_texture(loader, source);
      }

      if (!SDL_LockSurface(source))
      {
        SDL_DestroySurface(mask);
        return duplicate_texture(loader, source);
      }

      if (!SDL_LockSurface(mask))
      {
        SDL_UnlockSurface(source);
        SDL_DestroySurface(mask);
        return duplicate_texture(loader, source);
      }

      auto* dst_pixels = static_cast<Uint32*>(mask->pixels);
      const int dst_stride = mask->pitch / static_cast<int>(sizeof(Uint32));
      const int pixel_count = source->w * source->h;
      if (pixel_count <= 0)
      {
        SDL_UnlockSurface(mask);
        SDL_UnlockSurface(source);
        SDL_DestroySurface(mask);
        return duplicate_texture(loader, source);
      }

      bool has_transparency = false;
      for (int y = 0; y < source->h && !has_transparency; y++)
      {
        for (int x = 0; x < source->w; x++)
        {
          Uint8 r, g, b, a;
          read_surface_rgba(source, x, y, r, g, b, a);
          if (a != 0xff)
          {
            has_transparency = true;
            break;
          }
        }
      }

      Uint8 bg_r = 0, bg_g = 0, bg_b = 0, bg_a = 0;
      read_surface_rgba(source, 0, 0, bg_r, bg_g, bg_b, bg_a);

      const SDL_PixelFormatDetails* mask_format = SDL_GetPixelFormatDetails(mask->format);
      if (!mask_format)
      {
        SDL_UnlockSurface(mask);
        SDL_UnlockSurface(source);
        SDL_DestroySurface(mask);
        return duplicate_texture(loader, source);
      }

      for (int y = 0; y < source->h; y++)
      {
        for (int x = 0; x < source->w; x++)
        {
          Uint8 r, g, b, a;
          read_surface_rgba(source, x, y, r, g, b, a);

          Uint8 out_alpha = 0;
          if (has_transparency)
          {
            out_alpha = a;
          }
          else if (!(r == bg_r && g == bg_g && b == bg_b && a == bg_a))
          {
            out_alpha = 0xff;
          }

          dst_pixels[(y * dst_stride) + x] =
            SDL_MapRGBA(mask_format, nullptr, 0xff, 0xff, 0xff, out_alpha);
        }
      }

      SDL_UnlockSurface(mask);
      SDL_UnlockSurface(source);

      SDL_Texture* texture = loader.create_texture(mask);
      SDL_DestroySurface(mask);
      return texture;
    }

    bool refresh_alpha_mask(RenderContext& rc, SDL_Texture* source, SDL_Texture* mask)
    {
      Uint8 red = 0xff, green = 0xff, blue = 0xff, alpha = 0xff;
      SDL_BlendMode draw_blend = SDL_BLENDMODE_NONE;
      if (!SDL_GetRenderDrawColor(rc.renderer, &red, &green, &blue, &alpha) ||
          !SDL_GetRenderDrawBlendMode(rc.renderer, &draw_blend))
      {
        return false;
      }

      const SDL_Color draw_color{red, green, blue, alpha};
      SDL_Texture* previous_target = rc.current_render_target;
      if (!SDL_SetRenderTarget(rc.renderer, mask)) return false;
      rc.current_render_target = mask;

      SDL_SetTextureBlendMode(source, SDL_BLENDMODE_NONE);
      SDL_SetTextureColorMod(source, 0xff, 0xff, 0xff);
      SDL_SetTextureAlphaMod(source, 0xff);
      bool copied = SDL_RenderTexture(rc.renderer, source, nullptr, nullptr);
      SDL_SetTextureBlendMode(source, SDL_BLENDMODE_BLEND);

      bool whitened = false;
      if (copied && SDL_SetRenderDrawColor(rc.renderer, 0xff, 0xff, 0xff, 0xff) &&
          SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_ADD))
      {
        whitened = SDL_RenderFillRect(rc.renderer, nullptr);
      }

      SDL_SetRenderDrawBlendMode(rc.renderer, draw_blend);
      SDL_SetRenderDrawColor(rc.renderer,
                             draw_color.r,
                             draw_color.g,
                             draw_color.b,
                             draw_color.a);
      rc.set_render_target(previous_target);
      return copied && whitened;
    }

    void destroy_image_asset(Bundle& bundle, const std::string& asset_id)
    {
      auto image = bundle.images.find(asset_id);
      if (image != bundle.images.end())
      {
        if (image->second) SDL_DestroyTexture(image->second);
        bundle.images.erase(image);
      }

      auto source = bundle.image_sources.find(asset_id);
      if (source != bundle.image_sources.end())
      {
        if (source->second) SDL_DestroySurface(source->second);
        bundle.image_sources.erase(source);
      }

      auto tint_mask = bundle.tint_masks.find(asset_id);
      if (tint_mask != bundle.tint_masks.end())
      {
        if (tint_mask->second) SDL_DestroyTexture(tint_mask->second);
        bundle.tint_masks.erase(tint_mask);
      }

      auto alpha_mask = bundle.alpha_masks.find(asset_id);
      if (alpha_mask != bundle.alpha_masks.end())
      {
        if (alpha_mask->second.texture) SDL_DestroyTexture(alpha_mask->second.texture);
        bundle.alpha_masks.erase(alpha_mask);
      }
    }

    void upsert_image_dependency(Runtime::ResourceDependencies& deps,
                                 const Runtime::ImageDependency& dependency)
    {
      auto existing = std::find_if(deps.images.begin(),
                                   deps.images.end(),
                                   [&](const Runtime::ImageDependency& image)
                                   { return image.resource_id == dependency.resource_id; });
      if (existing == deps.images.end())
      {
        deps.images.push_back(dependency);
      }
      else
      {
        *existing = dependency;
      }
    }

    void erase_image_dependency(Runtime::ResourceDependencies& deps,
                                const std::string& resource_id)
    {
      auto& images = deps.images;
      images.erase(std::remove_if(images.begin(),
                                  images.end(),
                                  [&](const Runtime::ImageDependency& image)
                                  { return image.resource_id == resource_id; }),
                   images.end());
    }
  } // namespace

  Registry::Registry(RenderContext& ctx,
                     std::string base_path,
                     Roo::FileSystem* file_system)
    : loader(ctx, std::move(base_path), file_system)
  {
    embedded_fonts["pixils"]["autoega-8x14"] = &Assets::autoega_8x14_ttf;
  }

  void Registry::use_file_system(Roo::FileSystem& file_system)
  {
    loader.use_file_system(file_system);
  }

  Registry::~Registry()
  {
    for (auto& [_, record] : bundles)
    {
      auto& bundle = record.bundle;
      for (auto& [__, texture] : bundle.images)
      {
        if (texture) SDL_DestroyTexture(texture);
      }

      for (auto& [__, surface] : bundle.image_sources)
      {
        if (surface) SDL_DestroySurface(surface);
      }

      for (auto& [__, texture] : bundle.tint_masks)
      {
        if (texture) SDL_DestroyTexture(texture);
      }

      for (auto& [__, mask] : bundle.alpha_masks)
      {
        if (mask.texture) SDL_DestroyTexture(mask.texture);
      }

      for (auto& [__, sound] : bundle.sounds)
      {
        if (sound) MIX_DestroyAudio(sound);
      }

      for (auto& [__, music] : bundle.music)
      {
        if (music) MIX_DestroyAudio(music);
      }
    }
  }

  void Registry::load_embedded_assets()
  {
    if (this->is_loaded("pixils")) return;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return;

    Bundle bundle;
    auto load_image = [&](const std::string& name, const Assets::EmbeddedAsset& asset)
    {
      if (auto* surface = loader.load_surface_from_memory(asset.data, asset.size))
      {
        bundle.images[name] = loader.create_texture(surface);
        bundle.image_sources[name] = surface;
      }
    };

    load_image("console-font", Assets::consolefont_png);
    load_image("pixils-logo", Assets::pixils_logo_png);
    load_image("win311-checkmark", Assets::win311_checkmark_png);
    load_image("win311-control-button", Assets::win311_control_button_png);
    load_image("win311-minimize-button", Assets::win311_minimize_button_png);
    load_image("win311-system-font", Assets::win311systemfont_png);
    load_image("win95-minimize-button", Assets::win95_minimize_button_png);
    load_image("win95-system-font", Assets::win95systemfont_png);

    bundles.emplace("pixils",
                    BundleRecord{.declaration = {},
                                 .bundle = std::move(bundle),
                                 .generated_images = {},
                                 .loaded = true,
                                 .mutable_bundle = false});
  }

  bool Registry::is_loaded(const std::string& bundle_id)
  {
    auto bundle = this->bundles.find(bundle_id);
    return bundle != this->bundles.end() && bundle->second.loaded;
  }

  bool Registry::is_dynamic_bundle(const std::string& bundle_id) const
  {
    auto bundle = this->bundles.find(bundle_id);
    if (bundle == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    return bundle->second.mutable_bundle;
  }

  void Registry::declare_bundle(const std::string& bundle_id,
                                const Runtime::ResourceDependencies& deps,
                                bool mutable_bundle)
  {
    auto existing = this->bundles.find(bundle_id);
    if (existing != this->bundles.end())
    {
      if (existing->second.mutable_bundle != mutable_bundle)
      {
        throw std::runtime_error("Bundle already declared with different mutability: " +
                                 bundle_id);
      }
      existing->second.declaration = deps;
      return;
    }

    this->bundles.emplace(bundle_id,
                          BundleRecord{.declaration = deps,
                                       .bundle = {},
                                       .generated_images = {},
                                       .loaded = false,
                                       .mutable_bundle = mutable_bundle});
  }

  void Registry::declare_dynamic_bundle(const std::string& bundle_id)
  {
    declare_bundle(bundle_id, Runtime::ResourceDependencies{}, true);
  }

  void Registry::create_dynamic_bundle(const std::string& bundle_id,
                                       const Runtime::ResourceDependencies& deps)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      this->bundles.emplace(bundle_id,
                            BundleRecord{.declaration = deps,
                                         .bundle = {},
                                         .generated_images = {},
                                         .loaded = false,
                                         .mutable_bundle = true});
      if (!deps.images.empty()) image_generation_++;
      return;
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }

    for (const auto& image : deps.images)
    {
      add_image(bundle_id, image);
    }
    if (!deps.sounds.empty()) record->second.declaration.sounds = deps.sounds;
    if (!deps.music.empty()) record->second.declaration.music = deps.music;
    if (!deps.fonts.empty()) record->second.declaration.fonts = deps.fonts;
  }

  void Registry::add_image(const std::string& bundle_id,
                           const Runtime::ImageDependency& dependency)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }

    upsert_image_dependency(record->second.declaration, dependency);
    record->second.generated_images.erase(dependency.resource_id);
    image_generation_++;
    if (!record->second.loaded) return;

    destroy_image_asset(record->second.bundle, dependency.resource_id);
    this->loader.load_image_asset(record->second.bundle, dependency);
  }

  void Registry::add_generated_image(const std::string& bundle_id,
                                     const std::string& resource_id,
                                     SDL_Texture* texture,
                                     SDL_Surface* surface,
                                     Dimension size,
                                     bool readback)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }
    if (!texture)
    {
      throw std::runtime_error("Generated image texture is null: " + bundle_id + "/" +
                               resource_id);
    }
    if (!record->second.loaded)
    {
      record->second.bundle = this->loader.load_bundle_assets(record->second.declaration);
      record->second.loaded = true;
    }

    erase_image_dependency(record->second.declaration, resource_id);
    destroy_image_asset(record->second.bundle, resource_id);
    record->second.bundle.images.emplace(resource_id, texture);
    if (surface) record->second.bundle.image_sources.emplace(resource_id, surface);
    record->second.generated_images[resource_id] = {.size = size, .readback = readback};
    image_generation_++;
  }

  Registry::GeneratedImageUpdate Registry::update_generated_image(
    const std::string& bundle_id,
    const std::string& resource_id,
    Dimension size,
    std::optional<bool> readback)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }

    auto generated_image = record->second.generated_images.find(resource_id);
    if (generated_image == record->second.generated_images.end())
    {
      throw std::runtime_error("Generated image does not exist: " + bundle_id + "/" +
                               resource_id);
    }
    if (generated_image->second.size.w != size.w || generated_image->second.size.h != size.h)
    {
      throw std::runtime_error("Generated image size mismatch: " + bundle_id + "/" +
                               resource_id);
    }
    if (readback) generated_image->second.readback = *readback;
    if (!record->second.loaded)
    {
      record->second.bundle = this->loader.load_bundle_assets(record->second.declaration);
      record->second.loaded = true;
    }

    auto image = record->second.bundle.images.find(resource_id);
    if (image == record->second.bundle.images.end() || !image->second)
    {
      throw std::runtime_error("Generated image texture is missing: " + bundle_id + "/" +
                               resource_id);
    }

    auto source = record->second.bundle.image_sources.find(resource_id);
    if (source != record->second.bundle.image_sources.end())
    {
      if (source->second) SDL_DestroySurface(source->second);
      record->second.bundle.image_sources.erase(source);
    }

    auto tint_mask = record->second.bundle.tint_masks.find(resource_id);
    if (tint_mask != record->second.bundle.tint_masks.end())
    {
      if (tint_mask->second) SDL_DestroyTexture(tint_mask->second);
      record->second.bundle.tint_masks.erase(tint_mask);
    }

    image_generation_++;

    auto alpha_mask = record->second.bundle.alpha_masks.find(resource_id);
    if (alpha_mask != record->second.bundle.alpha_masks.end())
    {
      alpha_mask->second.dirty = true;
    }

    return {.texture = image->second, .readback = generated_image->second.readback};
  }

  void Registry::replace_generated_image_source(const std::string& bundle_id,
                                                const std::string& resource_id,
                                                SDL_Surface* surface)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }
    if (record->second.generated_images.find(resource_id) ==
        record->second.generated_images.end())
    {
      throw std::runtime_error("Generated image does not exist: " + bundle_id + "/" +
                               resource_id);
    }

    auto source = record->second.bundle.image_sources.find(resource_id);
    if (source != record->second.bundle.image_sources.end())
    {
      if (source->second) SDL_DestroySurface(source->second);
      record->second.bundle.image_sources.erase(source);
    }
    if (surface) record->second.bundle.image_sources.emplace(resource_id, surface);

    auto tint_mask = record->second.bundle.tint_masks.find(resource_id);
    if (tint_mask != record->second.bundle.tint_masks.end())
    {
      if (tint_mask->second) SDL_DestroyTexture(tint_mask->second);
      record->second.bundle.tint_masks.erase(tint_mask);
    }
    image_generation_++;
  }

  void Registry::remove_image(const std::string& bundle_id, const std::string& resource_id)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    if (!record->second.mutable_bundle)
    {
      throw std::runtime_error("Bundle is not dynamic: " + bundle_id);
    }

    erase_image_dependency(record->second.declaration, resource_id);
    record->second.generated_images.erase(resource_id);
    image_generation_++;

    if (record->second.loaded)
    {
      destroy_image_asset(record->second.bundle, resource_id);
    }
  }

  std::vector<Runtime::ImageDependency> Registry::image_dependencies(
    const std::string& bundle_id) const
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    return record->second.declaration.images;
  }

  Dimension Registry::generated_image_size(const std::string& bundle_id,
                                           const std::string& resource_id) const
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }

    auto image = record->second.generated_images.find(resource_id);
    if (image == record->second.generated_images.end())
    {
      throw std::runtime_error("Generated image does not exist: " + bundle_id + "/" +
                               resource_id);
    }
    return image->second.size;
  }

  std::unordered_map<std::string, Dimension> Registry::generated_image_sizes(
    const std::string& bundle_id) const
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      throw std::runtime_error("Unknown bundle: " + bundle_id);
    }
    std::unordered_map<std::string, Dimension> sizes;
    for (const auto& [resource_id, generated_image] : record->second.generated_images)
    {
      sizes[resource_id] = generated_image.size;
    }
    return sizes;
  }

  void Registry::load(const std::string& bundle_id,
                      const Runtime::ResourceDependencies& deps)
  {
    auto record = this->bundles.find(bundle_id);
    if (record == this->bundles.end())
    {
      this->bundles.emplace(bundle_id,
                            BundleRecord{.declaration = deps,
                                         .bundle = this->loader.load_bundle_assets(deps),
                                         .generated_images = {},
                                         .loaded = true,
                                         .mutable_bundle = false});
      image_generation_++;
      return;
    }

    Bundle replacement = this->loader.load_bundle_assets(deps);
    for (auto& [__, mask] : record->second.bundle.alpha_masks)
    {
      if (mask.texture) SDL_DestroyTexture(mask.texture);
    }
    record->second.bundle = std::move(replacement);
    record->second.loaded = true;
    image_generation_++;
  }

  SDL_Texture* Registry::get_image(const std::string& bundle_id, const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    if (!bundle.images.count(asset_id)) return nullptr;

    return bundle.images.at(asset_id);
  }

  SDL_Surface* Registry::get_image_surface(const std::string& bundle_id,
                                           const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    auto source = bundle.image_sources.find(asset_id);
    if (source == bundle.image_sources.end()) return nullptr;
    return source->second;
  }

  SDL_Texture* Registry::get_tint_mask(const std::string& bundle_id,
                                       const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    auto cached = bundle.tint_masks.find(asset_id);
    if (cached != bundle.tint_masks.end()) return cached->second;

    auto source = bundle.image_sources.find(asset_id);
    if (source == bundle.image_sources.end()) return nullptr;

    SDL_Texture* tint_mask = create_tint_mask_texture(loader, source->second);
    bundle.tint_masks.emplace(asset_id, tint_mask);
    return tint_mask;
  }

  SDL_Texture* Registry::get_alpha_mask(RenderContext& rc,
                                        const std::string& bundle_id,
                                        const std::string& asset_id)
  {
    SDL_Texture* source = get_image(bundle_id, asset_id);
    if (!source) return nullptr;

    Bundle& bundle = bundles.at(bundle_id).bundle;
    auto [mask, inserted] = bundle.alpha_masks.try_emplace(asset_id);
    if (inserted)
    {
      int width = 0, height = 0;
      if (!get_texture_size(source, &width, &height) || width <= 0 || height <= 0)
      {
        bundle.alpha_masks.erase(mask);
        throw std::runtime_error("Cannot determine image alpha mask size: " + bundle_id +
                                 "/" + asset_id);
      }

      mask->second.texture = create_texture_nearest(rc.renderer,
                                                    SDL_PIXELFORMAT_RGBA8888,
                                                    SDL_TEXTUREACCESS_TARGET,
                                                    width,
                                                    height);
      if (!mask->second.texture)
      {
        bundle.alpha_masks.erase(mask);
        throw std::runtime_error("Cannot create image alpha mask: " + bundle_id + "/" +
                                 asset_id);
      }
      SDL_SetTextureBlendMode(mask->second.texture, SDL_BLENDMODE_BLEND);
    }

    if (mask->second.dirty)
    {
      if (!refresh_alpha_mask(rc, source, mask->second.texture))
      {
        throw std::runtime_error("Cannot refresh image alpha mask: " + bundle_id + "/" +
                                 asset_id);
      }
      mask->second.dirty = false;
    }
    return mask->second.texture;
  }

  MIX_Audio* Registry::get_sound(const std::string& bundle_id, const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    if (!bundle.sounds.count(asset_id)) return nullptr;

    return bundle.sounds.at(asset_id);
  }

  MIX_Audio* Registry::get_music(const std::string& bundle_id, const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    if (!bundle.music.count(asset_id)) return nullptr;

    return bundle.music.at(asset_id);
  }

  std::optional<std::string> Registry::get_font_path(const std::string& bundle_id,
                                                     const std::string& asset_id)
  {
    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return std::nullopt;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    auto font = bundle.fonts.find(asset_id);
    if (font == bundle.fonts.end()) return std::nullopt;

    return font->second;
  }

  const Assets::EmbeddedAsset* Registry::get_embedded_font(const std::string& bundle_id,
                                                           const std::string& asset_id)
  {
    auto embedded_bundle = embedded_fonts.find(bundle_id);
    if (embedded_bundle != embedded_fonts.end())
    {
      auto embedded_font = embedded_bundle->second.find(asset_id);
      if (embedded_font != embedded_bundle->second.end()) return embedded_font->second;
    }

    if (!this->is_loaded(bundle_id))
    {
      auto it = this->bundles.find(bundle_id);
      if (it == this->bundles.end()) return nullptr;
      this->load(bundle_id, it->second.declaration);
    }

    Bundle& bundle = this->bundles.at(bundle_id).bundle;

    auto font = bundle.embedded_fonts.find(asset_id);
    if (font == bundle.embedded_fonts.end()) return nullptr;

    return font->second;
  }
} // namespace Pixils::Asset
