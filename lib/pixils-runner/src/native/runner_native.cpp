#include <pixils/client.h>
#include <pixils/context.h>
#include <pixils/init_sdl.h>
#include <pixils/script.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <roo-package/application.h>
#include <roo-package/manifest.h>
#include <roo-package/native_abi.h>
#include <roo-package/native_loader.h>
#include <roo-package/runtime_environment.h>
#include <roo/exec.h>
#include <roo/form.h>
#include <roo/io/dir_root_file_system.h>
#include <roo/namespace.h>
#include <roo/reader.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <vector>

namespace
{
  struct LaunchTarget
  {
    std::filesystem::path asset_base_path;
    std::vector<std::string> load_path;
    std::vector<Roo::NamespaceRoot> namespace_roots;
    std::vector<std::string> source_files;
    std::vector<std::string> entry_points;
    std::optional<Roo::Package::LoadPlan> package_plan;
  };

  Roo::Package::LoadPlan pixils_host_load_plan(Roo::Package::LoadPlan plan)
  {
    std::erase_if(
      plan.native_libraries,
      [](const Roo::Package::NativeLibrary& library)
      { return library.name == "pixils-native" || library.name == "pixils-runner-native"; });
    return plan;
  }

  std::optional<std::string> configured_asset_base(
    const std::map<std::string, std::string>& config)
  {
    auto config_it = config.find("pixils");
    if (config_it == config.end()) return std::nullopt;

    Roo::Reader reader;
    auto forms = reader.read_sexps(config_it->second);
    if (forms.size() != 1 || forms[0]->get_type() != Roo::Form::MAP)
    {
      throw Roo::RooException("Invalid pixils package config: expected map, got " +
                              config_it->second);
    }

    auto& children = forms[0]->get_children();
    if (children.size() % 2 != 0)
    {
      throw Roo::RooException("Invalid pixils package config: uneven map form.");
    }

    for (size_t i = 0; i < children.size(); i += 2)
    {
      if (children[i]->get_type() == Roo::Form::KEYWORD &&
          children[i]->as<Roo::AST::Keyword>().get_identifier() == "asset-base")
      {
        if (children[i + 1]->get_type() != Roo::Form::STRING)
        {
          throw Roo::RooException(
            "Invalid pixils package config: :asset-base must be a string.");
        }
        return children[i + 1]->as<Roo::AST::String>().value;
      }
    }

    return std::nullopt;
  }

  std::string package_last_error;

  const std::vector<std::filesystem::path>& directory_entrypoint_candidates()
  {
    static const std::vector<std::filesystem::path> candidates{
      "core.roo",
      "src/core.roo",
      "main.roo",
      "src/main.roo",
      "game.roo",
      "src/game.roo",
    };
    return candidates;
  }

  std::optional<std::filesystem::path> find_directory_entrypoint(
    const std::filesystem::path& directory)
  {
    for (const auto& candidate : directory_entrypoint_candidates())
    {
      auto path = directory / candidate;
      if (std::filesystem::exists(path)) return std::filesystem::canonical(path);
    }
    return std::nullopt;
  }

  LaunchTarget script_launch_target(const std::filesystem::path& script_path)
  {
    auto canonical_path = std::filesystem::canonical(script_path);
    auto script_dir = canonical_path.parent_path();
    return LaunchTarget{
      .asset_base_path = script_dir,
      .load_path = {script_dir.string()},
      .namespace_roots = {},
      .source_files = {canonical_path.filename().string()},
      .entry_points = {},
      .package_plan = std::nullopt,
    };
  }

  LaunchTarget package_launch_target(const std::filesystem::path& package_root)
  {
    Roo::DirRootFileSystem manifest_fs("/");
    auto manifest =
      Roo::Package::read_manifest(manifest_fs, (package_root / "package.edn").string());
    auto plan = Roo::Package::resolve_load_plan(manifest_fs, package_root.string());
    auto asset_base_path = package_root;
    if (auto asset_base = configured_asset_base(manifest.config))
    {
      asset_base_path = std::filesystem::canonical(package_root / *asset_base);
    }
    else if (!manifest.load_roots.empty())
    {
      asset_base_path = package_root / manifest.load_roots.front();
    }

    LaunchTarget target{
      .asset_base_path = asset_base_path,
      .load_path =
        Roo::Package::merge_load_paths(plan,
                                       {std::filesystem::current_path().string(), "/"}),
      .namespace_roots = plan.namespace_roots,
      .source_files = {},
      .entry_points = manifest.entry_points,
      .package_plan = plan,
    };

    if (target.entry_points.empty())
    {
      auto script_path = find_directory_entrypoint(package_root);
      if (script_path.has_value())
      {
        auto script_dir = script_path->parent_path();
        target.load_path.insert(target.load_path.begin(), script_dir.string());
        target.source_files = {script_path->filename().string()};
      }
    }

    return target;
  }

  std::optional<LaunchTarget> resolve_launch_target(std::filesystem::path path)
  {
    if (!std::filesystem::exists(path)) return std::nullopt;

    path = std::filesystem::canonical(path);

    if (!std::filesystem::is_directory(path)) return script_launch_target(path);

    if (std::filesystem::exists(path / "package.edn"))
    {
      auto target = package_launch_target(path);
      if (!target.entry_points.empty() || !target.source_files.empty()) return target;
      return std::nullopt;
    }

    auto script_path = find_directory_entrypoint(path);
    if (!script_path.has_value()) return std::nullopt;

    return script_launch_target(*script_path);
  }

  void register_application_worker_environment(Roo::Runtime& runtime,
                                               const LaunchTarget& target)
  {
    if (!target.package_plan.has_value()) return;

    Roo::Package::ApplicationRuntimeSpec runtime_spec =
      Roo::Package::make_directory_application_runtime_spec(*target.package_plan,
                                                            target.load_path);
    Roo::WorkerEnvironmentFactory environment_factory =
      Roo::Package::make_application_runtime_factory(std::move(runtime_spec));
    runtime.worker_registry().register_environment("application",
                                                   std::move(environment_factory));
  }

  std::string required_context_string(const Roo::sptr_val& context, const std::string& key)
  {
    auto value = Roo::Dict::get_property(context, Roo::keyword(key));
    if (!value || value->type == Roo::Value::Type::NIL)
    {
      throw Roo::InvocationException("pixils.runner/run missing context key :" + key);
    }
    if (value->type != Roo::Value::Type::STRING)
    {
      throw Roo::TypeError("pixils.runner/run context key :" + key + " must be a string");
    }
    return value->str();
  }

  std::vector<std::string> context_arguments(const Roo::sptr_val& context)
  {
    auto value = Roo::Dict::get_property(context, Roo::keyword("args"));
    if (!value || value->type == Roo::Value::Type::NIL) return {};
    if (value->type != Roo::Value::Type::VECTOR)
    {
      throw Roo::TypeError("pixils.runner/run context key :args must be a vector");
    }

    std::vector<std::string> arguments;
    for (const auto& entry : Roo::get_children(*value))
    {
      if (entry->type != Roo::Value::Type::STRING)
      {
        throw Roo::TypeError("pixils.runner/run context key :args must contain strings");
      }
      arguments.push_back(entry->str());
    }
    return arguments;
  }

  void run_target(const LaunchTarget& target, const std::vector<std::string>& arguments)
  {
    auto sdl = Pixils::init_sdl("Pixils", Pixils::SDLLifetime::HOSTED);
    if (!sdl)
    {
      throw Roo::InvocationException("Failed to initialize SDL.");
    }

    Pixils::RenderContext& ctx = sdl->render_context();

    Roo::Package::LoadedNativePackages native_packages;
    Roo::Runtime runtime =
      Pixils::init_roo_runtime(ctx,
                               "main",
                               [&target, &arguments](Pixils::RuntimeConfiguration* cfg)
                               {
                                 cfg->load_path = target.load_path;
                                 cfg->namespace_roots = target.namespace_roots;
                                 cfg->asset_base_path = target.asset_base_path.string();
                                 cfg->arguments = arguments;
                               },
                               {});

    if (target.package_plan.has_value())
    {
      Roo::Package::LoadPlan host_plan = pixils_host_load_plan(*target.package_plan);
      native_packages = Roo::Package::load_native_libraries(runtime, host_plan);
      register_application_worker_environment(runtime, target);
      Roo::Package::load_autoloads(runtime, host_plan);
    }

    for (const auto& source_file : target.source_files)
    {
      runtime.read_file(source_file);
    }

    for (const auto& entry_point : target.entry_points)
    {
      runtime.eval("(ns pixils.package-entry (:require " + entry_point + "))",
                   "<package-entry>");
    }

    Pixils::Client client(runtime, ctx);
    client.run();
  }

  std::filesystem::path compiled_asset_base(
    const Roo::Package::ApplicationRuntimeSpec& spec)
  {
    const auto* package = Roo::Package::Application::root_package(spec.load_plan);
    if (!package)
    {
      throw Roo::RooException("Compiled Pixils application has no root package.");
    }
    if (spec.resource_root.empty())
    {
      throw Roo::RooException("Compiled Pixils application has no resource root.");
    }
    if (const auto configured = configured_asset_base(package->config))
    {
      const std::filesystem::path base(*configured);
      if (base.is_absolute())
      {
        throw Roo::RooException("Compiled Pixils asset base must be package-relative.");
      }
      return (spec.resource_root / base).lexically_normal();
    }
    if (package->load_roots.empty()) return spec.resource_root;
    const auto relative = std::filesystem::path(package->load_roots.front())
                            .lexically_relative(package->package_root);
    if (relative.empty() || *relative.begin() == "..")
    {
      throw Roo::RooException("Compiled Pixils load root is outside its package.");
    }
    return (spec.resource_root / relative).lexically_normal();
  }

  void run_compiled_target(const Roo::Package::ApplicationRuntimeSpec& spec,
                           const std::vector<std::string>& arguments)
  {
    auto sdl = Pixils::init_sdl("Pixils", Pixils::SDLLifetime::HOSTED);
    if (!sdl)
    {
      throw Roo::InvocationException("Failed to initialize SDL.");
    }
    Pixils::RenderContext& ctx = sdl->render_context();
    auto inputs = spec.make_inputs();
    Roo::Runtime runtime(inputs.file_system.get(), std::move(inputs.namespace_source));
    runtime.get_options() = spec.runtime_options;
    Roo::Package::LoadPlan host_plan = pixils_host_load_plan(spec.load_plan);
    Roo::Package::configure_runtime_namespace_roots(runtime, host_plan);
    runtime.register_namespaces(Pixils::make_roo_native_namespaces(ctx, arguments));
    Pixils::initialize_roo_runtime(ctx, runtime, compiled_asset_base(spec).string());
    runtime.eval("(ns main)");
    auto native_packages = Roo::Package::load_native_libraries(runtime, host_plan);
    runtime.worker_registry().register_environment(
      "application", Roo::Package::make_application_runtime_factory(spec));
    Roo::Package::load_autoloads(runtime,
                                 host_plan,
                                 spec.autoload_loader_namespace,
                                 spec.autoload_source_name);
    const auto* package = Roo::Package::Application::root_package(host_plan);
    if (!package || package->entry_points.empty())
    {
      throw Roo::RooException("Compiled Pixils application has no entry points.");
    }
    for (const auto& entry_point : package->entry_points)
    {
      runtime.eval("(ns pixils.package-entry (:require " + entry_point + "))",
                   "<package-entry>");
    }
    Pixils::Client client(runtime, ctx);
    client.run();
  }

  int load_native_package(const RooNativeHostV1* host);
  const char* last_error();

  namespace Function
  {
    FUNC(RunBangFunction, run);

    FUNC_IMPL(RunBangFunction,
              SIG((FN_ARGS((&Roo::Type::MAP)), EXEC_DISPATCH(&RunBangFunction::exec_run))));

    EXEC_BODY(RunBangFunction, exec_run)
    {
      auto arguments = context_arguments(args[0]);
      auto application = Roo::Dict::get_property(args[0],
                                                  Roo::keyword("application-runtime"));
      if (application && application->type != Roo::Value::Type::NIL)
      {
        run_compiled_target(
          Roo::Package::application_runtime_spec_from_value(application), arguments);
        return Roo::Constant::NIL;
      }
      auto package_root = required_context_string(args[0], "package-root");
      auto target = resolve_launch_target(package_root);
      if (!target.has_value())
      {
        throw Roo::InvocationException("No Pixils launch target found for package '" +
                                       package_root + "'.");
      }

      run_target(*target, arguments);
      return Roo::Constant::NIL;
    }
  } // namespace Function

  class RunnerNativeNamespace : public Roo::Namespace
  {
   public:
    RunnerNativeNamespace()
      : Roo::Namespace("pixils.runner.native")
    {
      values.emplace("run!", Function::RunBangFunction::make());
    }
  };

  int load_native_package(const RooNativeHostV1* host)
  {
    package_last_error.clear();
    try
    {
      auto ns = std::make_unique<RunnerNativeNamespace>();
      ns->set_origin(Roo::Namespace::Origin::native());
      if (host->register_namespace(host->user, ns.release()) != 0)
      {
        return 1;
      }
      return 0;
    }
    catch (const std::exception& e)
    {
      package_last_error = e.what();
      return 1;
    }
  }

  const char* last_error()
  {
    return package_last_error.c_str();
  }
} // namespace

extern "C" ROO_NATIVE_EXPORT const RooNativePackageV1* roo_native_package_v1()
{
  static const RooNativePackageV1 package{
    ROO_NATIVE_ABI_VERSION,
    sizeof(RooNativePackageV1),
    "pixils-runner-native",
    "0.1.0",
    ROO_NATIVE_CXX_ABI,
    load_native_package,
    last_error,
  };
  return &package;
}
