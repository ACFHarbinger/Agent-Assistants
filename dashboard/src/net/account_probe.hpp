#pragma once

// Asks a control server, through GET /health, whose a token is.

#include <QObject>
#include <QString>

#include <functional>

#include "core/account.hpp"
#include "core/url_policy.hpp"

namespace rp::dashboard {

// Calls `done` once, unless `context` dies first. An empty token sends no header.
void probe_identity(const ParsedControlUrl& url, const QString& token, QObject* context,
                    std::function<void(const account::HealthIdentity&)> done);

// The same, waiting in a local event loop. For the start of the program.
account::HealthIdentity probe_identity_now(const ParsedControlUrl& url, const QString& token);

}  // namespace rp::dashboard
