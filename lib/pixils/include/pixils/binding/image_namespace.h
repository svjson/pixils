#ifndef PIXILS__IMAGE_NAMESPACE_H
#define PIXILS__IMAGE_NAMESPACE_H

#include <roo/exec.h>
#include <roo/namespace.h>

namespace Pixils::Script
{
  inline constexpr std::string_view NS__PIXILS__IMAGE = "pixils.image";

  inline constexpr std::string_view FN__HEIGHT = "height";
  inline constexpr std::string_view FN__COLOR_AT = "color-at";
  inline constexpr std::string_view FN__RECT = "rect";
  inline constexpr std::string_view FN__SIZE = "size";
  inline constexpr std::string_view FN__TRACE_POLYGONS = "trace-polygons";
  inline constexpr std::string_view FN__WRITE_FILE_BANG = "write-file!";
  inline constexpr std::string_view FN__WIDTH = "width";

  namespace Function
  {
    FUNC(ImageColorAt, color_at);
    FUNC(ImageHeight, height);
    FUNC(ImageRect, rect, rect_with_offset);
    FUNC(ImageSize, size);
    FUNC(ImageTracePolygons, trace_polygons, trace_polygons_with_opts);
    /*!
     * @brief Write an image resource to an image file.
     *
     * The destination may be a path string or a map containing required
     * `:path` and optional `:format`. Without `:format`, the filename extension
     * selects PNG, BMP, or JPEG. `:format` accepts `:png`, `:bmp`, or `:jpeg`
     * and takes precedence over the extension. Relative paths resolve through
     * the Roo filesystem, and existing files are overwritten. Missing images,
     * unsupported formats, and write failures raise errors.
     *
     * Usage:
     * @code
     * (pixils.image/write-file! :project-assets/brick "out/brick.png")
     * (pixils.image/write-file! :project-assets/brick
     *                           {:path "out/brick.png" :format :png})
     * @endcode
     *
     * | Arg         | Description                                         |
     * | ----------- | --------------------------------------------------- |
     * | image       | Qualified keyword identifying an image resource.   |
     * | destination | Path string or map with `:path` and optional `:format`. |
     *
     * @return Nil after a successful write.
     */
    FUNC(ImageWriteFileBang, write_file);
    FUNC(ImageWidth, width);
  } // namespace Function

  class ImageNamespace : public Roo::Namespace
  {
   public:
    ImageNamespace();
  };
} // namespace Pixils::Script

#endif /* PIXILS__IMAGE_NAMESPACE_H */
