#include "binding/projection_namespace.h"
#include "binding/query_namespace.h"
#include "binding/render_namespace.h"

#include <exception>
#include <memory>
#include <roo-package/native_abi.h>
#include <roo/namespace.h>
#include <string>
#include <vector>

namespace
{
  std::string package_last_error;

  std::vector<std::unique_ptr<Roo::Namespace>> make_native_namespaces()
  {
    std::vector<std::unique_ptr<Roo::Namespace>> namespaces;
    namespaces.emplace_back(std::make_unique<Pixils::Tilemap::Script::RenderNamespace>());
    namespaces.emplace_back(
      std::make_unique<Pixils::Tilemap::Script::ProjectionNamespace>());
    namespaces.emplace_back(std::make_unique<Pixils::Tilemap::Script::QueryNamespace>());
    return namespaces;
  }

  int load_native_package(const RooNativeHostV1* host)
  {
    package_last_error.clear();
    try
    {
      auto namespaces = make_native_namespaces();
      for (auto& ns : namespaces)
      {
        ns->set_origin(Roo::Namespace::Origin::native());
        if (host->register_namespace(host->user, ns.release()) != 0)
        {
          return 1;
        }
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
    "pixils-tilemap-native",
    "0.1.0",
    ROO_NATIVE_CXX_ABI,
    load_native_package,
    last_error,
  };
  return &package;
}
