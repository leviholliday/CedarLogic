#!/usr/bin/env python3
"""Every C API function the apps call (CedarCore.h, CedarMessage.h, CedarSync.h,
CedarClassroom.h) stops a C++ exception at its edge (ApiGuard.h): its body is a
function-try-block ending in CL_API_CATCH or CL_API_CATCH_VOID. An exception
that left a cl_* function would unwind into Swift, Win32 or GTK code, which is
undefined behaviour (in practice the app quits).

Functions a macro makes (ClassroomCApi.cpp's CLASS_FIELD and the like: a
#define whose body defines cl_..._##name) count as guarded when the macro's
body has the try and the catch; --fix doesn't edit macros. Every function a
header declares has to be found defined, so a new way of defining them can't
slip past the check.

  api-guard.py <repo-root>          check: list any cl_* definition without the guard
  api-guard.py <repo-root> --fix    add the guard where it's missing

Run by ctest (api_guard_check) in mac/Tools/headless.
"""
import os
import re
import sys

HEADERS = ["mac/CedarCore/include/CedarCore.h", "mac/CedarCore/include/CedarMessage.h",
           "mac/CedarCore/include/CedarStatsAsk.h",
           # Sync and Classroom: C APIs of their own, built apart from the engine
           # (sync-selftest.sh, classroom-selftest.sh) but called by the apps too.
           "mac/CedarCore/include/CedarSync.h", "mac/CedarCore/include/CedarClassroom.h"]


def api_names(root):
    names = set()
    for h in HEADERS:
        text = open(os.path.join(root, h), encoding="utf-8").read()
        text = re.sub(r"//[^\n]*", "", text)
        for m in re.finditer(r"\b(cl_[a-z0-9_]+)\s*\(", text):
            names.add(m.group(1))
    return names


def skip_ws_comments(s, i):
    while i < len(s):
        if s[i].isspace():
            i += 1
        elif s.startswith("//", i):
            i = s.index("\n", i)
        elif s.startswith("/*", i):
            i = s.index("*/", i) + 2
        else:
            break
    return i


def match_close(s, i, open_ch, close_ch):
    """s[i] is open_ch; the index of its matching close_ch, skipping strings,
    character literals and comments."""
    depth = 0
    n = len(s)
    while i < n:
        c = s[i]
        if s.startswith("//", i):
            i = s.index("\n", i)
            continue
        if s.startswith("/*", i):
            i = s.index("*/", i) + 2
            continue
        if c == 'R' and s.startswith('R"', i) and (i == 0 or not (s[i - 1].isalnum() or s[i - 1] == '_')):
            j = s.index("(", i)
            delim = s[i + 2:j]
            i = s.index(")" + delim + '"', j) + len(delim) + 2
            continue
        if c == "'" and i > 0 and s[i - 1].isalnum():
            i += 1  # a digit separator (1'000)
            continue
        if c == '"' or c == "'":
            j = i + 1
            while s[j] != c:
                j += 2 if s[j] == "\\" else 1
            i = j + 1
            continue
        if c == open_ch:
            depth += 1
        elif c == close_ch:
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise ValueError("unbalanced")


DEF = re.compile(r"^(?P<ret>[A-Za-z_][^\n;{}()#=/]*?)\b(?P<name>cl_[a-z0-9_]+)\(", re.M)


def scan(path, names):
    """(name, return type, index of the body's {, index of its }, guarded)."""
    s = open(path, encoding="utf-8").read()
    found = []
    for m in DEF.finditer(s):
        if m.group("name") not in names:
            continue
        ret = m.group("ret").strip()
        if ret.startswith(("static", "return", "else", "if", "case")):
            continue
        close = match_close(s, m.end() - 1, "(", ")")
        i = skip_ws_comments(s, close + 1)
        guarded = s.startswith("try", i) and not (s[i + 3].isalnum() or s[i + 3] == "_")
        if guarded:
            i = skip_ws_comments(s, i + 3)
        if i >= len(s) or s[i] != "{":
            continue  # a declaration
        end = match_close(s, i, "{", "}")
        found.append((m.group("name"), ret, i, end, guarded))
    return s, found


# #define NAME(a, b, ...) \ <body defining cl_prefix_##a(...)>
MACRO = re.compile(r"^#define\s+(?P<macro>[A-Z_][A-Z0-9_]*)\((?P<params>[^)]*)\)(?P<body>(?:[^\n]*\\\n)*[^\n]*)", re.M)


def scan_macros(path, names):
    """(name, macro, guarded) for each cl_* function a macro in the file makes."""
    s = open(path, encoding="utf-8").read()
    found = []
    for m in MACRO.finditer(s):
        params = [p.strip() for p in m.group("params").split(",")]
        body = m.group("body").replace("\\\n", "\n")
        made = re.search(r"\b(cl_[a-z0-9_]*)##(\w+)\s*\(", body)
        if not made or made.group(2) not in params:
            continue
        at = params.index(made.group(2))
        # The function's parameter list, then try, then the body ... the catch.
        close = match_close(body, made.end() - 1, "(", ")")
        rest = body[close + 1:]
        guarded = re.match(r"\s*try\s*\{", rest) is not None and re.search(r"\}\s*CL_API_CATCH(_VOID)?\s*$", rest) is not None
        for inv in re.finditer(r"^%s\(" % re.escape(m.group("macro")), s, re.M):
            args = s[inv.end() - 1:match_close(s, inv.end() - 1, "(", ")")]
            arg = args[1:].split(",")[at].strip()
            name = made.group(1) + arg
            if name in names:
                found.append((name, m.group("macro"), guarded))
    return found


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    root = sys.argv[1]
    fix = "--fix" in sys.argv[2:]
    names = api_names(root)
    core = os.path.join(root, "mac/CedarCore")
    missing = []
    defined = set()
    for f in sorted(os.listdir(core)):
        if not f.endswith(".cpp"):
            continue
        path = os.path.join(core, f)
        s, found = scan(path, names)
        for name, ret, a, b, guarded in found:
            defined.add(name)
            if not guarded:
                missing.append((f, name))
        for name, macro, guarded in scan_macros(path, names):
            defined.add(name)
            if not guarded:
                missing.append((f, "%s (made by %s; add the guard to the macro by hand)" % (name, macro)))
        if fix:
            edits = [(a, b, ret) for name, ret, a, b, guarded in found if not guarded]
            for a, b, ret in sorted(edits, reverse=True):
                plain = re.sub(r'^extern\s+"C"\s*', "", ret)
                catch = " CL_API_CATCH_VOID" if plain == "void" else " CL_API_CATCH"
                s = s[:b + 1] + catch + s[b + 1:]
                s = s[:a] + "try " + s[a:]
            if edits:
                if '#include "ApiGuard.h"' not in s:
                    # After the file's last #include before the first guarded function.
                    incs = [m for m in re.finditer(r'^#include [^\n]*\n', s, re.M) if m.start() < edits[0][0]]
                    at = incs[-1].end() if incs else 0
                    s = s[:at] + '#include "ApiGuard.h"\n' + s[at:]
                open(path, "w", encoding="utf-8").write(s)
    if fix:
        made = [m for m in missing if " (made by " in m[1]]
        print("guarded %d functions" % (len(missing) - len(made)))
        for f, name in made:
            print("  not changed: %s: %s" % (f, name))
        return 0
    unfound = sorted(names - defined)
    print("%d C API functions defined in mac/CedarCore, %d without the exception guard, %d declared but not found"
          % (len(defined), len(missing), len(unfound)))
    for f, name in missing:
        print("  %s: %s" % (f, name))
    for name in unfound:
        print("  not found: %s" % name)
    return 1 if missing or unfound or not defined else 0


if __name__ == "__main__":
    sys.exit(main())
