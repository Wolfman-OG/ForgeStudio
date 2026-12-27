#pragma once

#include <QString>

namespace forgestudio {

// "system" keeps the desktop's look; "light" and "dark" use Qt's Fusion style.
void applyTheme(const QString& theme);

}  // namespace forgestudio
