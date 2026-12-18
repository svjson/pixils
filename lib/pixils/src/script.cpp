
#include "pixils/script.h"

#include <pixils/asset/registry.h>
#include <pixils/binding/audio_namespace.h>
#include <pixils/binding/clipboard_namespace.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/binding/font_namespace.h>
#include <pixils/binding/image_namespace.h>
#include <pixils/binding/keyboard_namespace.h>
#include <pixils/binding/line_namespace.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>
#include <pixils/binding/polygon_namespace.h>
#include <pixils/binding/rect_namespace.h>
#include <pixils/binding/render_namespace.h>
#include <pixils/binding/resource_namespace.h>
#include <pixils/binding/state_counter_namespace.h>
#include <pixils/binding/state_timer_namespace.h>
#include <pixils/binding/ui/style/style_namespace.h>
#include <pixils/binding/ui/ui_namespace.h>
#include <pixils/embedded_lisp_sources.h>
#include <pixils/font_registry.h>
#include <pixils/ui/components/rich_text.h>
#include <pixils/ui/components/text_node.h>

#include <roo/io/dir_root_file_system.h>
#include <roo/io/embedded_file_system.h>
#include <roo/io/file_system_namespace_source.h>
#include <roo/lang/io/io_namespace.h>
#include <roo/ordered_namespace_source.h>

namespace Pixils
{
  namespace
  {
    Roo::EmbeddedFileSystem& embedded_lisp_file_system()
    {
      static Roo::EmbeddedFileSystem fs(EmbeddedLisp::core_sources());
      return fs;
    }

    std::unique_ptr<Roo::NamespaceSource> make_namespace_source(
      std::unique_ptr<Roo::NamespaceSource> application_source)
    {
      std::vector<std::unique_ptr<Roo::NamespaceSource>> sources;
      sources.push_back(std::make_unique<Roo::FileSystemNamespaceSource>(
        &embedded_lisp_file_system(),
        std::vector<std::string>{".roo"},
        std::vector<Roo::NamespaceRoot>{{"pixils.ui.theme", "ui/themes"},
                                        {"pixils.ui", "ui"}}));
      sources.push_back(std::move(application_source));
      return std::make_unique<Roo::OrderedNamespaceSource>(std::move(sources));
    }

    void load_embedded_namespaces(Roo::Runtime& runtime)
    {
      std::string source = "(ns pixils.embedded.autoload (:require";
      for (const auto& namespace_name : EmbeddedLisp::core_namespaces())
      {
        source += " " + std::string(namespace_name);
      }
      source += "))";
      runtime.eval(source, "<pixils-embedded-autoload>");
    }

    std::vector<std::unique_ptr<Roo::Namespace>> make_native_namespaces(
      std::unique_ptr<Roo::Namespace> pixils_namespace)
    {
      std::vector<std::unique_ptr<Roo::Namespace>> namespaces;
      namespaces.push_back(std::move(pixils_namespace));
      namespaces.push_back(std::make_unique<Pixils::Script::ResourceNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::FontNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::AudioNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::ClipboardNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::ColorNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::ImageNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::KeyboardNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::PointNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::PolygonNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::RectNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::RenderNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::StateCounterNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::LineNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::StateTimerNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::StyleNamespace>());
      namespaces.push_back(std::make_unique<Pixils::Script::UINamespace>());
      return namespaces;
    }
  } // namespace

  std::vector<std::unique_ptr<Roo::Namespace>> make_roo_native_namespaces(
    RenderContext& ctx, const std::vector<std::string>& arguments)
  {
    return make_native_namespaces(
      std::make_unique<Pixils::Script::PixilsNamespace>(ctx, arguments));
  }

  std::vector<std::unique_ptr<Roo::Namespace>> make_roo_native_namespaces(
    std::unique_ptr<RenderContext> ctx, const std::vector<std::string>& arguments)
  {
    return make_native_namespaces(
      std::make_unique<Pixils::Script::PixilsNamespace>(std::move(ctx), arguments));
  }

  void install_native_namespaces(RenderContext& ctx, RuntimeConfiguration& config)
  {
    auto namespaces = make_roo_native_namespaces(ctx, config.arguments);
    namespaces.push_back(std::make_unique<Roo::Namespace>(Roo::make_io_namespace()));
    for (auto& custom : config.native_namespaces)
    {
      namespaces.push_back(std::move(custom));
    }
    config.native_namespaces = std::move(namespaces);
  }

  void initialize_roo_runtime(RenderContext& ctx,
                              Roo::Runtime& runtime,
                              const std::string& asset_base_path)
  {
    ctx.asset_registry = std::make_unique<Asset::Registry>(ctx,
                                                           asset_base_path,
                                                           &runtime.file_system());
    ctx.font_registry = std::make_unique<FontRegistry>(ctx.asset_registry.get());
    if (ctx.renderer)
    {
      ctx.asset_registry->load_embedded_assets();
    }
    UI::Components::register_text_node_component(runtime);
    UI::Components::register_rich_text_component(runtime);
    load_embedded_namespaces(runtime);
  }

  Roo::Runtime init_roo_runtime(RenderContext& ctx,
                                const std::string& default_namespace,
                                const std::vector<std::string>& source_files)
  {
    return init_roo_runtime(ctx, default_namespace, nullptr, source_files);
  }
  Roo::Runtime init_roo_runtime(RenderContext& ctx,
                                const std::string& default_namespace,
                                std::function<void(RuntimeConfiguration*)> init_fn,
                                const std::vector<std::string>& source_files)
  {
    RuntimeConfiguration rtconfig{};
    rtconfig.load_path = {"."};

    if (init_fn)
    {
      init_fn(&rtconfig);
    }

    install_native_namespaces(ctx, rtconfig);

    std::unique_ptr<Roo::FileSystem> fs = std::move(rtconfig.file_system);
    if (!fs) fs = std::make_unique<Roo::DirRootFileSystem>(rtconfig.load_path);
    auto* application_fs = fs.get();

    Roo::Runtime roo_runtime(default_namespace,
                             std::move(rtconfig.native_namespaces),
                             std::move(fs));
    auto application_source = std::move(rtconfig.namespace_source);
    if (!application_source)
    {
      application_source = std::make_unique<Roo::FileSystemNamespaceSource>(
        application_fs, std::vector<std::string>{".roo"}, rtconfig.namespace_roots);
    }
    roo_runtime.set_namespace_source(make_namespace_source(std::move(application_source)));
    initialize_roo_runtime(ctx, roo_runtime, rtconfig.asset_base_path);
    roo_runtime.eval("(ns " + default_namespace + ")");
    for (auto& file_name : source_files)
    {
      roo_runtime.read_file(file_name);
    }

    return roo_runtime;
  }

  std::unique_ptr<Roo::Runtime> make_roo_runtime(
    RenderContext& ctx,
    const std::string& default_namespace,
    const std::vector<std::string>& source_files)
  {
    return make_roo_runtime(ctx, default_namespace, nullptr, source_files);
  }

  std::unique_ptr<Roo::Runtime> make_roo_runtime(
    RenderContext& ctx,
    const std::string& default_namespace,
    std::function<void(RuntimeConfiguration*)> init_fn,
    const std::vector<std::string>& source_files)
  {
    RuntimeConfiguration rtconfig{};
    rtconfig.load_path = {"."};

    if (init_fn)
    {
      init_fn(&rtconfig);
    }

    install_native_namespaces(ctx, rtconfig);

    std::unique_ptr<Roo::FileSystem> fs = std::move(rtconfig.file_system);
    if (!fs) fs = std::make_unique<Roo::DirRootFileSystem>(rtconfig.load_path);
    auto* application_fs = fs.get();

    auto roo_runtime = std::make_unique<Roo::Runtime>(default_namespace,
                                                      std::move(rtconfig.native_namespaces),
                                                      std::move(fs));
    auto application_source = std::move(rtconfig.namespace_source);
    if (!application_source)
    {
      application_source = std::make_unique<Roo::FileSystemNamespaceSource>(
        application_fs, std::vector<std::string>{".roo"}, rtconfig.namespace_roots);
    }
    roo_runtime->set_namespace_source(make_namespace_source(std::move(application_source)));
    initialize_roo_runtime(ctx, *roo_runtime, rtconfig.asset_base_path);
    roo_runtime->eval("(ns " + default_namespace + ")");
    for (auto& file_name : source_files)
    {
      roo_runtime->read_file(file_name);
    }

    return roo_runtime;
  }
} // namespace Pixils
