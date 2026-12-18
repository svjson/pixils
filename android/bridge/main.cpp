extern "C" int roo_application_run(int argc, char** argv);

extern "C" int SDL_main(int argc, char** argv)
{
  return roo_application_run(argc, argv);
}
