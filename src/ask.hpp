#pragma once

#include <QString>

#include "core/endpoint.hpp"

namespace forgestudio {

// --ask: start the model, run one request in the workspace, print what happens and stop.
int runAsk(const QString& dataDir, const QString& workspace, const QString& prompt,
           bool allowWrites);

// --ask against an online service: no local model is started.
int runAskOnline(const QString& workspace, const QString& prompt, bool allowWrites,
                 const Endpoint& endpoint);

}  // namespace forgestudio
