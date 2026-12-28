#!/usr/bin/env python3
"""api-guard.py against a tiny tree of its own: it passes guarded functions,
fails one that lacks the guard, one a macro makes without it and one a header
declares that's nowhere defined, and --fix puts the guard in. A checker that
quietly stopped finding anything would otherwise still pass.

  api-guard-selftest.py
"""
import os
import subprocess
import sys
import tempfile

GUARD = os.path.join(os.path.dirname(os.path.abspath(__file__)), "api-guard.py")
HEADERS = ["CedarCore.h", "CedarMessage.h", "CedarSync.h", "CedarClassroom.h"]

GOOD = "int cl_one(void) try { return 1; } CL_API_CATCH\n"
BARE = "void cl_two(int a) { (void)a; }\n"
MACRO = "#define FIELD(name) \\\n\tint cl_field_##name(void) { return 0; }\nFIELD(x)\n"


def run(declared, source, *flags):
    with tempfile.TemporaryDirectory() as root:
        core = os.path.join(root, "mac", "CedarCore")
        os.makedirs(os.path.join(core, "include"))
        for i, h in enumerate(HEADERS):
            with open(os.path.join(core, "include", h), "w") as f:
                f.write(declared if i == 0 else "")
        with open(os.path.join(core, "A.cpp"), "w") as f:
            f.write(source)
        r = subprocess.run([sys.executable, GUARD, root, *flags], capture_output=True, text=True)
        with open(os.path.join(core, "A.cpp")) as f:
            return r.returncode, r.stdout, f.read()


failed = 0


def check(ok, what, out=""):
    global failed
    print(("  ok   " if ok else "  FAIL ") + what)
    if not ok:
        failed += 1
        print(out)


code, out, _ = run("int cl_one(void);", GOOD)
check(code == 0, "a guarded function passes", out)
code, out, _ = run("int cl_one(void); void cl_two(int a);", GOOD + BARE)
check(code == 1 and "A.cpp: cl_two" in out and "A.cpp: cl_one" not in out, "a function without the guard fails, by name", out)
code, out, _ = run("int cl_one(void); int cl_gone(void);", GOOD)
check(code == 1 and "not found: cl_gone" in out, "a declared function that isn't found fails", out)
code, out, _ = run("int cl_field_x(void);", MACRO)
check(code == 1 and "cl_field_x (made by FIELD" in out, "a macro's function without the guard fails", out)
code, out, _ = run("// nothing", "")
check(code == 1, "finding no functions at all fails", out)
code, out, fixed = run("void cl_two(int a);", BARE, "--fix")
check("void cl_two(int a) try {" in fixed and "CL_API_CATCH_VOID" in fixed and '#include "ApiGuard.h"' in fixed, "--fix adds the guard", fixed)

print("api guard selftest: %d FAILED" % failed if failed else "api guard selftest: all passed")
sys.exit(1 if failed else 0)
