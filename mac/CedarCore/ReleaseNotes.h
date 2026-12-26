// What an update does, for the Windows and Linux apps' "a new version is ready" question (the Mac's
// Sparkle window shows the whole notes already). The apps already read GitHub's list of the
// Releases repo's releases to find the newest one; this picks that release's notes out of the
// list and turns them into a few short lines:
//
//   - the bullet points ("- " or "* " at the start of a line) before the install part of the
//     notes ("## Install", "## Download" or the first ``` block), in their order;
//   - Markdown taken out (**bold**, `code`, [text](link), <tags>, \escapes);
//   - a point for other computers left out ("Mac: ..." on Linux), and "Linux: " taken off one
//     for this one;
//   - each cut to its first sentence, and to kMaxLine characters at a word.
//
// The notes are GitHub's text, not part of the signed list of files: they are only ever shown as
// plain text, never followed, and the link the question offers is always the site's own
// (notesLink), so a changed release body can't send anyone elsewhere.
#pragma once

#include <string>
#include <vector>

namespace clnotes {

constexpr size_t kMaxLine = 140;    // characters (UTF-8 counted as characters)
constexpr size_t kMaxBody = 64 * 1024;

struct Highlights {
	std::vector<std::string> lines;   // at most `max`
	size_t more = 0;                  // further points not shown
};

// The body of the release tagged `tag` in GitHub's list of releases (the JSON array the apps
// fetch), or "" when it isn't there, has none, or the list can't be read.
std::string bodyOf(const std::string& listJson, const std::string& tag);

// The notes' main points for `platform` ("windows" or "linux"; "mac" works too), as above.
Highlights highlights(const std::string& body, const std::string& platform, size_t max = 4);

// That version's notes on the site's What's New page: https://cedarlogic.netlify.app/whats-new/#v4.1.1
// (the page alone when `tag` isn't "v" and a version).
std::string notesLink(const std::string& tag);

// Help > Release Notes: the running version's notes on that page. `version` is the app's own
// ("4.1.1", or "4.1.0", shown and tagged as 4.1); the page alone for anything that isn't a version.
std::string versionNotesLink(const std::string& version);

// The question's text: "What's new:\n• a\n• b\n…and 3 more.\n\n" (or "" with no points), for the
// apps to put before their own words.
std::string promptText(const Highlights& h);

}  // namespace clnotes
