#pragma once

#include <QString>

namespace forgestudio {

// --ask: start the model, run one request in the workspace, print what happens and stop.
int runAsk(const QString& dataDir, const QString& workspace, const QString& prompt,
           bool allowWrites);

}  // namespace forgestudio
