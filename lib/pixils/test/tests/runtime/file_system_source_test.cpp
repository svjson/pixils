#include <pixils/context.h>
#include <pixils/script.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <roo/exception.h>
#include <roo/io/dir_root_file_system.h>
#include <roo/io/file_system_namespace_source.h>
#include <roo/runtime.h>

TEST(PixilsRuntimeFileSystem, namespace_sources_do_not_redirect_application_io)
{
  const auto root = std::filesystem::temp_directory_path() /
                    ("pixils-runtime-files-" + std::to_string(
                      std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root / "src");
  std::ofstream(root / "src/sample.roo") << "(ns sample) (def value 42)";
  std::ofstream(root / "data.txt") << "application data";

  Pixils::RenderContext context{};
  auto runtime = Pixils::make_roo_runtime(
    context,
    "test",
    [&root](Pixils::RuntimeConfiguration* config)
    {
      config->file_system = std::make_unique<Roo::DirRootFileSystem>(root.string());
      config->namespace_source = std::make_unique<Roo::FileSystemNamespaceSource>(
        std::make_unique<Roo::DirRootFileSystem>((root / "src").string()),
        std::vector<std::string>{".roo"},
        std::vector<Roo::NamespaceRoot>{});
    },
    {});

  runtime->eval("(ns test (:require sample))");
  EXPECT_EQ(runtime->eval("sample/value")->to_string(), "42");
  EXPECT_EQ(runtime->eval(R"((roo.io/slurp! "data.txt"))")->str(), "application data");
  EXPECT_THROW(runtime->eval(R"((roo.io/slurp! "sample.roo"))"), Roo::RooException);

  std::filesystem::remove_all(root);
}
