#ifndef PIXILS__ASSET__REGISTRY_H
#define PIXILS__ASSET__REGISTRY_H

#include <pixils/asset/bundle.h>
#include <pixils/asset/loader.h>
#include <pixils/context.h>
#include <pixils/geom.h>
#include <pixils/runtime/mode.h>

#include <optional>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct MIX_Audio;
struct SDL_Texture;
struct SDL_Surface;
namespace Roo { class FileSystem; }

namespace Pixils::Asset
{
  class Registry
  {
    struct BundleRecord
    {
      Runtime::ResourceDependencies declaration;
      Bundle bundle;
      struct GeneratedImage
      {
        Dimension size;
        bool readback = true;
      };
      std::unordered_map<std::string, GeneratedImage> generated_images;
      bool loaded = false;
      bool mutable_bundle = false;
    };

    Loader loader;
    std::uint64_t image_generation_ = 1;

    std::unordered_map<std::string, BundleRecord> bundles;
    std::unordered_map<std::string,
                       std::unordered_map<std::string, const Assets::EmbeddedAsset*>>
      embedded_fonts;

   public:
    Registry(RenderContext& ctx,
             std::string base_path = "",
             Roo::FileSystem* file_system = nullptr);
    ~Registry();
    void use_file_system(Roo::FileSystem& file_system);

    /** Version of image resources for consumers that cache image-dependent data. */
    std::uint64_t image_generation() const { return image_generation_; }

    bool is_loaded(const std::string& bundle_id);
    bool is_dynamic_bundle(const std::string& bundle_id) const;

    /** Register a bundle's resource dependencies without loading them. The
     *  bundle is loaded on demand the first time get_image is called for it. */
    void declare_bundle(const std::string& bundle_id,
                        const Runtime::ResourceDependencies& deps,
                        bool mutable_bundle = false);
    void declare_dynamic_bundle(const std::string& bundle_id);
    void create_dynamic_bundle(const std::string& bundle_id,
                               const Runtime::ResourceDependencies& deps = {});
    void add_image(const std::string& bundle_id, const Runtime::ImageDependency& dependency);
    void add_generated_image(const std::string& bundle_id,
                             const std::string& resource_id,
                             SDL_Texture* texture,
                             SDL_Surface* surface,
                             Dimension size,
                             bool readback = true);
    struct GeneratedImageUpdate
    {
      SDL_Texture* texture = nullptr;
      bool readback = true;
    };
    GeneratedImageUpdate update_generated_image(const std::string& bundle_id,
                                                const std::string& resource_id,
                                                Dimension size,
                                                std::optional<bool> readback = std::nullopt);
    void replace_generated_image_source(const std::string& bundle_id,
                                        const std::string& resource_id,
                                        SDL_Surface* surface);
    void remove_image(const std::string& bundle_id, const std::string& resource_id);
    std::vector<Runtime::ImageDependency> image_dependencies(
      const std::string& bundle_id) const;
    Dimension generated_image_size(const std::string& bundle_id,
                                   const std::string& resource_id) const;
    std::unordered_map<std::string, Dimension> generated_image_sizes(
      const std::string& bundle_id) const;

    void load_embedded_assets();
    void load(const std::string& bundle_id, const Runtime::ResourceDependencies& deps);

    SDL_Texture* get_image(const std::string& bundle, const std::string& asset_id);
    SDL_Surface* get_image_surface(const std::string& bundle, const std::string& asset_id);
    SDL_Texture* get_tint_mask(const std::string& bundle, const std::string& asset_id);
    SDL_Texture* get_alpha_mask(RenderContext& rc,
                                const std::string& bundle,
                                const std::string& asset_id);
    MIX_Audio* get_sound(const std::string& bundle, const std::string& asset_id);
    MIX_Audio* get_music(const std::string& bundle, const std::string& asset_id);
    std::optional<std::string> get_font_path(const std::string& bundle,
                                             const std::string& asset_id);
    const Assets::EmbeddedAsset* get_embedded_font(const std::string& bundle,
                                                   const std::string& asset_id);
  };
} // namespace Pixils::Asset

#endif /* PIXILS__ASSET__REGISTRY_H */
