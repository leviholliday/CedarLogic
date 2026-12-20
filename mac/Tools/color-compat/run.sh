#!/bin/bash
# What readers that don't know about colours make of files that have them.
# (A question answered by test, 2026-12-19; no part of the app uses this.)
#   mac/Tools/color-compat/run.sh [site checkout]
# Native engines at each revision, the 2.3.8 wx app's own XMLParser.cpp and
# CircuitParse.cpp (its windows stubbed, v2stub/), and the website's reader.
set -uo pipefail
cd "$(dirname "$0")/../../.."
D=$PWD/mac/Tools/color-compat; T=$(mktemp -d /tmp/color-compat.XXXXXX); trap 'rm -rf "$T"' EXIT
for rev in v0.4 d2e97507; do
	R=$T/$rev; mkdir -p "$R"; git archive $rev include logic format mac/CedarCore src/gui mac/Tools | tar -x -C "$R"
	sed -i.bak '/^# The clipboard.s line format/,$d' "$R/mac/Tools/headless/CMakeLists.txt"
	cmake -S "$R/mac/Tools/headless" -B "$R/b" >/dev/null && cmake --build "$R/b" --target CedarCoreHeadless -j6 >/dev/null 2>&1
	c++ -std=c++17 -w -DCL_NO_WX -DCL_HEADLESS -I"$R"/{include,include/gui,include/gui/command,logic/include,format,mac/CedarCore,mac/CedarCore/include} \
		"$D/color_compat.cpp" "$R/b/libCedarCoreHeadless.a" -o "$T/t"
	echo "== CedarLogic at $rev"
	for f in "$D"/files/*.cdl; do
		case $(basename "$f") in xml-*) base=xml-plain ;; *) base=plain ;; esac
		"$T/t" res/cl_gatedefs.xml "$D/files/$base.cdl" "$f"
	done
done
echo "== wx 2.3.8 (XML)"
V=$T/v2; mkdir -p "$V/x/gui"; git archive v2.3.8 src/gui include logic | tar -x -C "$V"
for h in OscopeFrame MainApp guiGate guiWire GUICircuit GUICanvas; do echo '#include "stub.h"' > "$V/x/$h.h"; done
printf '#pragma once\n#include <string>\ninline std::string VERSION_NUMBER_STRING(){return "2.3.8";}\n' > "$V/x/version.h"
cp "$V"/src/gui/XMLParser.cpp "$V"/include/gui/{XMLParser,CircuitParse}.h "$V/x/"
sed 's#"../version.h"#"version.h"#' "$V/src/gui/CircuitParse.cpp" > "$V/x/CircuitParse.cpp"
{ printf '#include "stub.h"\nextern MainApp& wxGetApp();\n'; sed -n '/^void guiGate::saveGate(/,/^}/p' "$V/src/gui/guiGate.cpp"
  sed -n '/^void guiWire::saveWire(/,/^}/p' "$V/src/gui/guiWire.cpp"; cat "$D/v2stub/main-tail.cpp"; } > "$V/x/main.cpp"
(cd "$V/x" && c++ -std=c++17 -w -I. -I"$D/v2stub" -I"$V/logic/include" main.cpp XMLParser.cpp CircuitParse.cpp -o "$T/v2t")
for f in "$D"/files/xml-*.cdl; do
	rm -f "$T/o"; echo "$(basename "$f"): $("$T/v2t" "$f" "$T/o" 2>&1 | tail -2 | tr '\n' ' ') exit ${PIPESTATUS[0]}; saved: $(grep -c COLOR "$T/o" 2>/dev/null) colours, $(grep -cE '<[hv]segment>' "$T/o" 2>/dev/null) wire segments, turned gates $(grep '<gparam>angle' "$T/o" 2>/dev/null | grep -vc ' 0')"
done
if [ -n "${1:-}" ]; then echo "== the website's reader"; node "$D/web.mjs" "$1" "$D/files" "$T"; fi
