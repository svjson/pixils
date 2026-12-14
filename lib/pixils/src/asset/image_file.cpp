#include <pixils/asset/image_file.h>

#include <pixils/asset/registry.h>
#include <pixils/context.h>
#include <pixils/image_render.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_surface.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <system_error>

namespace Pixils::Asset::ImageFile
{
  namespace
  {
    Format format_from_path(const std::string& path)
    {
      std::string extension = std::filesystem::path(path).extension().string();
      std::transform(extension.begin(),
                     extension.end(),
                     extension.begin(),
                     [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
      if (extension == ".png") return Format::PNG;
      if (extension == ".bmp") return Format::BMP;
      if (extension == ".jpg" || extension == ".jpeg") return Format::JPEG;
      throw std::invalid_argument("Unsupported image file extension: " + extension);
    }
  } // namespace

  void write(RenderContext& rc,
             const std::string& bundle,
             const std::string& image,
             const std::string& path,
             std::optional<Format> format)
  {
    if (path.empty()) throw std::invalid_argument("Image file path must not be empty");

    const Format encoding = format ? *format : format_from_path(path);
    SDL_Texture* texture = rc.asset_registry->get_image(bundle, image);
    if (!texture) throw std::runtime_error("Image resource does not exist: " + bundle + "/" + image);

    SDL_Surface* surface = rc.asset_registry->get_image_surface(bundle, image);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> readback(nullptr,
                                                                        SDL_DestroySurface);
    if (!surface)
    {
      readback.reset(read_image_surface(rc, texture));
      surface = readback.get();
    }
    if (!surface)
      throw std::runtime_error("Could not read image pixels: " + bundle + "/" + image +
                               ": " + SDL_GetError());

    const std::filesystem::path destination(path);
    if (!destination.parent_path().empty())
    {
      std::error_code error;
      std::filesystem::create_directories(destination.parent_path(), error);
      if (error)
        throw std::runtime_error("Could not create image directory: " +
                                 destination.parent_path().string() + ": " + error.message());
    }

    bool written = false;
    switch (encoding)
    {
    case Format::PNG:
      written = IMG_SavePNG(surface, path.c_str());
      break;
    case Format::BMP:
      written = SDL_SaveBMP(surface, path.c_str());
      break;
    case Format::JPEG:
      written = IMG_SaveJPG(surface, path.c_str(), 90);
      break;
    }
    if (!written)
      throw std::runtime_error("Could not write image file: " + path + ": " + SDL_GetError());
  }
} // namespace Pixils::Asset::ImageFile
