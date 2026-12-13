// What the bridge needs from the operating system.
#pragma once

namespace lapis_bridge::platform {

// Keeps the module holding the bridge loaded until the process ends, so that an
// I/O thread left behind never runs unmapped code.
void pin_module() noexcept;

// True once the process is being torn down, when no thread may be waited for.
bool process_is_exiting() noexcept;

}
