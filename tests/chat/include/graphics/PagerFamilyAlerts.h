#pragma once

namespace graphics::PagerFamilyAlerts
{
enum class Mode { Off, Vibrate, Sound };
Mode getMode();
bool setMode(Mode mode);
}
