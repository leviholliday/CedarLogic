// What an update does: ReleaseNotes.h's rules.

#include "ReleaseNotes.h"
#include "AppMessage.h"   // kSite
#include "SyncJson.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include "ApiGuard.h"

namespace clnotes {

namespace {

// Valid UTF-8 only (a bad byte dropped), with control characters as spaces: what a label can show.
std::string cleanUtf8(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size();) {
		const unsigned char c = (unsigned char)s[i];
		size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
		if (n == 0 || i + n > s.size()) { i++; continue; }
		bool ok = true;
		for (size_t k = 1; k < n; k++)
			if (((unsigned char)s[i + k] & 0xC0) != 0x80) ok = false;
		if (n == 2 && c < 0xC2) ok = false;   // overlong
		if (!ok) { i++; continue; }
		if (n == 1 && (c < 0x20 || c == 0x7F)) out += ' ';
		else out.append(s, i, n);
		i += n;
	}
	return out;
}

size_t chars(const std::string& s) {
	size_t n = 0;
	for (unsigned char c : s) n += (c & 0xC0) != 0x80;
	return n;
}

// Spaces run together and trimmed.
std::string squeeze(const std::string& s) {
	std::string out;
	for (char c : s) {
		if (c == ' ' || c == '\t') {
			if (!out.empty() && out.back() != ' ') out += ' ';
		} else {
			out += c;
		}
	}
	while (!out.empty() && out.back() == ' ') out.pop_back();
	return out;
}

// One bullet's text with its Markdown taken out.
std::string plain(const std::string& md) {
	std::string out;
	for (size_t i = 0; i < md.size(); i++) {
		const char c = md[i];
		if (c == '\\' && i + 1 < md.size() && strchr("\\`*_{}[]()#+-.!<>|~", md[i + 1])) {
			out += md[++i];
		} else if (c == '*' || c == '`') {
			// emphasis and code marks
		} else if (c == '_' && i + 1 < md.size() && md[i + 1] == '_') {
			i++;
		} else if (c == '[') {
			// [text](link): the text
			const size_t close = md.find(']', i + 1);
			if (close != std::string::npos && close + 1 < md.size() && md[close + 1] == '(') {
				const size_t end = md.find(')', close + 2);
				if (end != std::string::npos) {
					out += plain(md.substr(i + 1, close - i - 1));
					i = end;
					continue;
				}
			}
			out += c;
		} else if (c == '<' && i + 1 < md.size() && (isalpha((unsigned char)md[i + 1]) || md[i + 1] == '/')) {
			const size_t end = md.find('>', i);
			if (end == std::string::npos) { out += c; continue; }
			i = end;
		} else if (c == '&') {
			static const char* const ents[][2] = { { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&#39;", "'" }, { "&nbsp;", " " } };
			bool done = false;
			for (const auto& e : ents)
				if (md.compare(i, strlen(e[0]), e[0]) == 0) {
					out += e[1];
					i += strlen(e[0]) - 1;
					done = true;
					break;
				}
			if (!done) out += c;
		} else {
			out += c;
		}
	}
	return squeeze(out);
}

// "Mac: ...", "Windows and Linux: ...": the computers a point is for (all when it names none).
// Sets `rest` to the point without the names; false when it's only for other computers.
bool forPlatform(const std::string& text, const std::string& platform, std::string& rest) {
	rest = text;
	const size_t colon = text.find(':');
	if (colon == std::string::npos || colon == 0 || colon > 40) return true;
	const std::string head = text.substr(0, colon);
	bool mine = false;
	size_t at = 0;
	while (at < head.size()) {
		while (at < head.size() && (head[at] == ' ' || head[at] == ',')) at++;
		size_t end = at;
		while (end < head.size() && head[end] != ' ' && head[end] != ',') end++;
		const std::string word = head.substr(at, end - at);
		if (word == "Mac" || word == "macOS") mine = mine || platform == "mac";
		else if (word == "Windows") mine = mine || platform == "windows";
		else if (word == "Linux") mine = mine || platform == "linux";
		else if (!word.empty() && word != "and" && word != "&") return true;   // not a list of computers
		at = end;
	}
	if (!mine) return false;
	rest = squeeze(text.substr(colon + 1));
	if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
	if (!rest.empty() && rest[0] >= 'a' && rest[0] <= 'z') rest[0] = (char)(rest[0] - 'a' + 'A');
	return !rest.empty();
}

// Its first sentence, at most kMaxLine characters (cut at a word, with "…").
std::string shortLine(const std::string& text) {
	std::string s = text;
	for (size_t i = 0; i + 1 < s.size(); i++) {
		if ((s[i] == '.' || s[i] == '!' || s[i] == '?') && s[i + 1] == ' ' && chars(s.substr(0, i)) >= 12) {
			// not "e.g." or "i.e."
			if (s[i] == '.' && i >= 3 && (s.compare(i - 3, 3, "e.g") == 0 || s.compare(i - 3, 3, "i.e") == 0)) continue;
			s.erase(i + 1);
			break;
		}
	}
	if (chars(s) <= kMaxLine) return s;
	// Cut to kMaxLine - 1 characters, back to a space, then "…".
	size_t n = 0, cut = 0;
	for (size_t i = 0; i < s.size(); i++) {
		if (((unsigned char)s[i] & 0xC0) != 0x80) {
			if (n == kMaxLine - 1) { cut = i; break; }
			n++;
		}
	}
	std::string head = s.substr(0, cut);
	const size_t space = head.rfind(' ');
	if (space != std::string::npos && space > head.size() / 2) head.erase(space);
	while (!head.empty() && strchr(" ,;:-", head.back())) head.pop_back();
	return head + "…";
}

bool isVersionTag(const std::string& tag) {
	if (tag.size() < 2 || tag.size() > 20 || tag[0] != 'v' || !isdigit((unsigned char)tag[1])) return false;
	for (size_t i = 1; i < tag.size(); i++)
		if (!isdigit((unsigned char)tag[i]) && tag[i] != '.') return false;
	return tag.back() != '.';
}

}  // namespace

std::string bodyOf(const std::string& listJson, const std::string& tag) {
	if (tag.empty()) return {};
	clsync::json::Value list;
	if (!clsync::json::parse(listJson, list) || !list.isArray()) return {};
	for (const clsync::json::Value& r : list.a) {
		if (!r.isObject() || r.str("tag_name") != tag) continue;
		std::string body = r.str("body");
		if (body.size() > kMaxBody) body.resize(kMaxBody);
		return body;
	}
	return {};
}

Highlights highlights(const std::string& body, const std::string& platform, size_t max) {
	Highlights h;
	size_t at = 0;
	const std::string text = body.size() > kMaxBody ? body.substr(0, kMaxBody) : body;
	while (at <= text.size()) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		std::string line = text.substr(at, end - at);
		at = end + 1;
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.compare(0, 3, "```") == 0 || line.compare(0, 10, "## Install") == 0 || line.compare(0, 11, "## Download") == 0) break;
		if (line.compare(0, 2, "- ") != 0 && line.compare(0, 2, "* ") != 0) continue;
		std::string point;
		if (!forPlatform(plain(cleanUtf8(line.substr(2))), platform, point) || point.empty()) continue;
		if (h.lines.size() < max) h.lines.push_back(shortLine(point));
		else h.more++;
	}
	return h;
}

std::string notesLink(const std::string& tag) {
	const std::string page = std::string(clmessage::kSite) + "whats-new/";
	return isVersionTag(tag) ? page + "#" + tag : page;
}

std::string versionNotesLink(const std::string& version) {
	std::string v = version;
	// A last ".0" isn't shown or tagged: 4.1.0 is v4.1 (the apps' shownVersion).
	if (std::count(v.begin(), v.end(), '.') == 2 && v.size() > 2 && v.compare(v.size() - 2, 2, ".0") == 0) v.resize(v.size() - 2);
	return notesLink("v" + v);
}

std::string promptText(const Highlights& h) {
	if (h.lines.empty()) return {};
	std::string out = "What's new:\n";
	for (const std::string& l : h.lines) out += "• " + l + "\n";
	if (h.more == 1) out += "…and 1 more.\n";
	else if (h.more > 1) out += "…and " + std::to_string(h.more) + " more.\n";
	return out + "\n";
}

}  // namespace clnotes

// For the Mac app (CedarCore.h): versionNotesLink, malloc'd.
extern "C" char* cl_release_notes_link(const char* version) try {
	return strdup(clnotes::versionNotesLink(version ? version : "").c_str());
} CL_API_CATCH
