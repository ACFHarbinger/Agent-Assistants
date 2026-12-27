#pragma once

// One process for each look of a capture. A window that has shown one look keeps what that look
// did to it: a splitter the larger text pushed, a list that was scrolled, a card that was
// folded. Taken in the same window, the next look's pictures would depend on the looks before
// it; taken in a process of its own, a picture depends on the code and on its look only.

#include <QDir>
#include <QStringList>

namespace rp::dashboard::capture {

// The first line of manifest.tsv.
extern const char* const kManifestHeader;

// The option the program passes itself: add to the manifest that is there, do not start one.
extern const char* const kOneOfMany;

struct Looks {
  QStringList themes, densities, scales, sizes;
  int count() const { return static_cast<int>(themes.size() * densities.size() * scales.size() * sizes.size()); }
};

// Starts `folder`'s manifest, then runs this program once for each look, one after the other,
// with the arguments it was given. Returns the run's exit code: 0, 1 when a look reported a
// misspelt size name or a missing picture, or the code of the first look that stopped.
int one_process_per_look(const QStringList& arguments, const QDir& folder, const Looks& looks);

}  // namespace rp::dashboard::capture
