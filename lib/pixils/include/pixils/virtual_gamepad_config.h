#ifndef PIXILS_VIRTUAL_GAMEPAD_CONFIG_H
#define PIXILS_VIRTUAL_GAMEPAD_CONFIG_H

namespace Pixils
{
  /** Requested virtual gamepad behavior for a program. */
  struct VirtualGamepadConfig
  {
    bool enabled = false;
    bool disable_when_controller_connected = false;
  };
} // namespace Pixils

#endif
