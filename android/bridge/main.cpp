#include "asset_file_system.h"
#include "storage_file_system.h"

#include <SDL3/SDL_log.h>

#include <exception>

#include <roo-package/runtime_environment.h>

extern "C" int roo_application_run_with_file_systems(
  int argc, char** argv, const Roo::Package::ApplicationFileSystems* host);

extern "C" int SDL_main(int argc, char** argv)
{
  try
  {
    Roo::Package::ApplicationFileSystems host;
    host.make_distribution = Pixils::Android::asset_file_system_factory();
    host.make_ordinary = Pixils::Android::storage_file_system_factory();
    return roo_application_run_with_file_systems(argc, argv, &host);
  }
  catch (const std::exception& e)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", e.what());
    return 1;
  }
}
