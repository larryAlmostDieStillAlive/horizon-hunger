#pragma once

#include <windows.h>

namespace hunger {

// Runs the mod until RequestStop(). Called on a dedicated thread.
void RunMod(HMODULE self);
void RequestStop();

}  // namespace hunger
