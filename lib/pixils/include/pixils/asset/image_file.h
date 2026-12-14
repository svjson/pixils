#ifndef PIXILS__ASSET__IMAGE_FILE_H
#define PIXILS__ASSET__IMAGE_FILE_H

#include <optional>
#include <string>

namespace Pixils
{
  struct RenderContext;
}

namespace Pixils::Asset::ImageFile
{
  enum class Format
  {
    PNG,
    BMP,
    JPEG
  };

  /**
   * Write a registered image to a file.
   *
   * The filename extension selects the format when format is omitted.
   * Supplying format overrides the extension. Parent directories are created
   * as needed, and an existing file is overwritten. Images without a cached
   * CPU surface are read back from their texture for this call.
   *
   * Args:
   *   rc: Rendering context containing the image registry.
   *   bundle: Bundle containing the image.
   *   image: Image identifier within the bundle.
   *   path: Destination path, absolute or relative to the process directory.
   *   format: Optional encoding; PNG, BMP, and JPEG are supported.
   * Returns:
   *   No value; errors are reported by exceptions.
   */
  void write(RenderContext& rc,
             const std::string& bundle,
             const std::string& image,
             const std::string& path,
             std::optional<Format> format = std::nullopt);
} // namespace Pixils::Asset::ImageFile

#endif
