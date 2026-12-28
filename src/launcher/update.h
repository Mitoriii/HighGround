#pragma once
// The project's latest release on GitHub, compared with this version: the launcher's "Check for update", and the
// game's Online menu, which opens only for an up to date version.

#include <string>

namespace swrots::launcher {

struct Transfer;

enum class Update { NotAsked, Asking, Same, Newer, Other, None, Failed };

// Asks GitHub for the latest release (it waits for the answer: from a thread of its own) and compares it with this
// version. `tag`: the release's, empty when there is none to show.
// Same: this version or an older one; Newer: an update is out; Other: one of the two is no version number.
Update AskLatestRelease(std::string& tag, Transfer* transfer);

// For the game: the question asked in the background, unless its last answer is recent; and what is known now.
void WantLatestRelease();
Update LatestReleaseState();

} // namespace swrots::launcher
