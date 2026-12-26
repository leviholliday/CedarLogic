// What an update does (mac/CedarCore/ReleaseNotes.h): the points the Windows and Linux apps show
// when they offer a new version. Headless, in CI under the sanitizers with the rest of
// mac/Tools/headless.
//   notes_check

#include "ReleaseNotes.h"

#include <cstdio>
#include <string>

static int fails = 0;
static void expect(const char* what, bool ok) {
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}
static std::string joined(const clnotes::Highlights& h) {
	std::string s;
	for (const std::string& l : h.lines) s += l + "|";
	return s;
}

int main() {
	using namespace clnotes;

	printf("the points\n");
	{
		// As 4.1.1's notes were written, with Windows line ends.
		const std::string body =
			"# CedarLogic 4.1.1\r\n\r\nAn update for **Mac, Windows and Linux**.\r\n\r\n## Fixed\r\n\r\n"
			"- **A wire no longer falls into two pieces** when you drag a bend.\r\n"
			"- **Undo after Tidy Up puts every wire back on its pins.** Connect Nearby, Disconnect or picking parts up.\r\n"
			"\r\n## Better\r\n\r\n**Tidy Up, keep rough layout**\r\n- Wires no longer loop round displays.\r\n"
			"* Captions stay with the part they label.\r\n  - a nested point isn't one\r\n"
			"- Fifth.\r\n- Sixth.\r\n\r\n## Install\r\n\r\n- Download it below.\r\n";
		const Highlights h = highlights(body, "linux");
		expect("the first four, Markdown out, the first sentence of each",
		       joined(h) == "A wire no longer falls into two pieces when you drag a bend.|Undo after Tidy Up puts every wire back on its pins.|"
		                    "Wires no longer loop round displays.|Captions stay with the part they label.|");
		expect("and how many more (not the install part's)", h.more == 2);
		expect("the question's text", promptText(h) ==
		                                  "What's new:\n• A wire no longer falls into two pieces when you drag a bend.\n"
		                                  "• Undo after Tidy Up puts every wire back on its pins.\n• Wires no longer loop round displays.\n"
		                                  "• Captions stay with the part they label.\n…and 2 more.\n\n");
		expect("two at most", highlights(body, "linux", 2).lines.size() == 2 && highlights(body, "linux", 2).more == 4);
		expect("a code block ends them too", joined(highlights("- one.\n```\n- two.\n```\n", "linux")) == "one.|");
	}
	printf("other computers\n");
	{
		const std::string body = "- **Mac: a link's circuit is kept.** More.\n- **Linux:** sync no longer closes a circuit.\n"
		                         "- Windows and Linux: both.\n- Note: not a computer.\n- Plain.\n";
		expect("on Linux: Mac's left out, Linux: taken off and capitalised",
		       joined(highlights(body, "linux")) == "Sync no longer closes a circuit.|Both.|Note: not a computer.|Plain.|");
		expect("on Windows", joined(highlights(body, "windows")) == "Both.|Note: not a computer.|Plain.|");
		expect("on the Mac", joined(highlights(body, "mac")) == "A link's circuit is kept.|Note: not a computer.|Plain.|");
	}
	printf("what's taken out\n");
	{
		expect("links keep their text", joined(highlights("- See [the notes](https://evil.example/x) now\n", "linux")) == "See the notes now|");
		expect("tags, code, escapes, entities",
		       joined(highlights("- <b>Bold</b> `code` \\*star\\* &amp; more\n", "linux")) == "Bold code *star* & more|");
		expect("control characters and bad UTF-8", joined(highlights(std::string("- a\x01" "b\xff\xc0 c\n"), "linux")) == "a b c|");
		expect("e.g. isn't the end of a sentence",
		       joined(highlights("- Gates, e.g. AND, work. More.\n", "linux")) == "Gates, e.g. AND, work.|");
		const std::string longer = "- " + std::string(30, 'x') + " " + std::string(200, 'y') + "\n";
		const std::string line = highlights(longer, "linux").lines.at(0);
		expect("a long point is cut, with an ellipsis", line.size() <= kMaxLine + 3 && line.substr(line.size() - 3) == "…");
		const std::string words = "- " + std::string(10, 'a') + std::string(60, ' ') + "word more words here and here and there to make it long enough "
		                          "to need cutting at a word somewhere past the end of the limit we set\n";
		const std::string cut = highlights(words, "linux").lines.at(0);
		expect("cut at a word", cut.find("  ") == std::string::npos && cut.substr(cut.size() - 3) == "…" && cut[cut.size() - 4] != ' ');
		std::string uni = "- ";
		for (int i = 0; i < 200; i++) uni += "é";
		const std::string u = highlights(uni + "\n", "linux").lines.at(0);
		expect("never cuts a character in half", u.size() % 2 == 1 && u.substr(u.size() - 3) == "…");
	}
	printf("nothing to say\n");
	{
		expect("no notes", highlights("", "linux").lines.empty() && promptText(highlights("", "linux")).empty());
		expect("no points", highlights("# Title\n\nJust words.\n", "windows").lines.empty());
		expect("only another computer's", highlights("- Mac: only.\n", "windows").lines.empty());
	}
	printf("from GitHub's list\n");
	{
		const std::string list = "[{\"tag_name\":\"v2\",\"body\":\"- two\\r\\n- \\u00e9\\\"q\\\"\"},{\"tag_name\":\"v1\",\"body\":\"- one\"},"
		                         "{\"tag_name\":\"v3\",\"body\":null}]";
		expect("the right release's body, unescaped", bodyOf(list, "v2") == "- two\r\n- é\"q\"" && bodyOf(list, "v1") == "- one");
		expect("none: missing, null, empty tag, not a list",
		       bodyOf(list, "v9").empty() && bodyOf(list, "v3").empty() && bodyOf(list, "").empty() && bodyOf("{}", "v1").empty() &&
		           bodyOf("[", "v1").empty());
	}
	printf("the link\n");
	{
		expect("to that version", notesLink("v4.1.1") == "https://cedarlogic.netlify.app/whats-new/#v4.1.1");
		expect("the page for anything else", notesLink("linux-native-testing") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                         notesLink("v4.1\"x") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                         notesLink("v") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                         notesLink("v4.") == "https://cedarlogic.netlify.app/whats-new/");
		// Help > Release Notes: the running version's.
		expect("the running version's", versionNotesLink("4.1.1") == "https://cedarlogic.netlify.app/whats-new/#v4.1.1" &&
		                                    versionNotesLink("0.3.17") == "https://cedarlogic.netlify.app/whats-new/#v0.3.17");
		expect("a last .0 left off, as shown and tagged", versionNotesLink("4.1.0") == "https://cedarlogic.netlify.app/whats-new/#v4.1" &&
		                                                     versionNotesLink("4.1") == "https://cedarlogic.netlify.app/whats-new/#v4.1" &&
		                                                     versionNotesLink("4.10.0") == "https://cedarlogic.netlify.app/whats-new/#v4.10");
		expect("the page for a version that isn't one",
		                                                    versionNotesLink("") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                                    versionNotesLink("4.1.1+") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                                    versionNotesLink("dev") == "https://cedarlogic.netlify.app/whats-new/" &&
		                                                    versionNotesLink("4.1-beta") == "https://cedarlogic.netlify.app/whats-new/");
	}
	printf(fails ? "notes_check: %d FAILED\n" : "notes_check: all passed\n", fails);
	return fails ? 1 : 0;
}
