# The engine with no drawing (CL_HEADLESS), and the checks and fuzzers that run
# on it, on any machine: macOS, Linux, Windows with clang. CI builds it with
# AddressSanitizer + UndefinedBehaviorSanitizer (.github/workflows/core-hardening.yml):
#
#   cmake -S mac/Tools/headless -B build/headless -G Ninja -DCL_SANITIZE=ON
#   cmake --build build/headless
#   ctest --test-dir build/headless --output-on-failure
#
# docs/CORE-HARDENING.md says what each check and fuzzer is for.
cmake_minimum_required(VERSION 3.16)
project(CedarCoreHeadless LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
# RelWithDebInfo, but with the asserts left in (it adds -DNDEBUG): CL_NDEBUG
# below takes them out on purpose.
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O1 -g")

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

option(CL_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)
option(CL_TSAN "Build with ThreadSanitizer (instead of CL_SANITIZE): for thread_check" OFF)
option(CL_LIBFUZZER "Also build fuzz_load_libfuzzer (clang's -fsanitize=fuzzer)" OFF)
# Release builds compile asserts out; the engine must handle bad state without
# them, so the checks are run both ways.
option(CL_NDEBUG "Compile the engine's asserts out, as a release build does" OFF)

if(CL_SANITIZE)
	# -fno-sanitize=vptr as the wx app's own sanitizer build (see the top-level
	# CMakeLists.txt): vptr disagrees with itself across differently built
	# copies of the same std:: template.
	add_compile_options(-fsanitize=address,undefined -fno-sanitize=vptr -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
	add_link_options(-fsanitize=address,undefined -fno-sanitize=vptr)
endif()

if(CL_TSAN)
	if(CL_SANITIZE)
		message(FATAL_ERROR "CL_TSAN and CL_SANITIZE can't be on together (ThreadSanitizer excludes AddressSanitizer)")
	endif()
	add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
	add_link_options(-fsanitize=thread)
endif()

# The engine: the same sources as mac/build.sh's CORE list, minus the drawing.
file(GLOB CL_COMMANDS "${ROOT}/src/gui/command/*.cpp")
list(FILTER CL_COMMANDS EXCLUDE REGEX "cmd(AddTab|DeleteTab)\\.cpp$")
file(GLOB CL_LOGIC "${ROOT}/logic/src/*.cpp")
file(GLOB CL_CEDARCORE "${ROOT}/mac/CedarCore/*.cpp")
list(FILTER CL_CEDARCORE EXCLUDE REGEX "CGScene\\.cpp$")
# Classroom and Sync run their own self-tests; nothing the checks here call
# needs them, and Sync's crypto comes from each platform's app.
list(FILTER CL_CEDARCORE EXCLUDE REGEX "/(Classroom|Sync)[^/]*\\.cpp$")

add_library(CedarCoreHeadless STATIC
	${ROOT}/src/gui/guiGate.cpp ${ROOT}/src/gui/guiWire.cpp ${ROOT}/src/gui/wireSegment.cpp
	${ROOT}/src/gui/klsCollisionChecker.cpp ${ROOT}/src/gui/GateLibrary.cpp ${ROOT}/src/gui/LibraryParse.cpp
	${ROOT}/src/gui/XMLParser.cpp ${ROOT}/src/gui/GUICircuitModel.cpp ${ROOT}/src/gui/RenderMode.cpp
	${ROOT}/src/gui/PaletteDrag.cpp ${ROOT}/src/gui/Settings.cpp ${ROOT}/src/gui/gl_defs.cpp
	${ROOT}/src/gui/CircuitParse.cpp ${ROOT}/src/gui/klsClipboard.cpp ${ROOT}/src/gui/CircuitEdits.cpp
	${ROOT}/src/gui/route/TrunkRouter.cpp ${ROOT}/src/gui/route/GridRouter.cpp ${ROOT}/src/gui/route/Layout.cpp
	${CL_COMMANDS}
	${CL_LOGIC}
	${ROOT}/format/circuit_file_io.cpp ${ROOT}/format/ink.cpp ${ROOT}/format/legacy_cdl.cpp ${ROOT}/format/migrate.cpp
	${ROOT}/format/numeric.cpp ${ROOT}/format/sexpr.cpp
	${CL_CEDARCORE}
)
target_compile_definitions(CedarCoreHeadless PUBLIC CL_NO_WX CL_HEADLESS _PRODUCTION_)
if(CL_NDEBUG)
	target_compile_definitions(CedarCoreHeadless PUBLIC NDEBUG)
endif()
target_include_directories(CedarCoreHeadless PUBLIC
	${ROOT}/include ${ROOT}/include/gui ${ROOT}/include/gui/command ${ROOT}/logic/include ${ROOT}/format
	${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)
target_compile_options(CedarCoreHeadless PRIVATE -Wno-deprecated-declarations -Wno-self-assign-field)
find_package(Threads REQUIRED)
target_link_libraries(CedarCoreHeadless PUBLIC Threads::Threads)

foreach(tool core_check fuzz_edit fuzz_load signal_colors_check part_colors_check palette_order_check examples_check)
	add_executable(${tool} ${ROOT}/mac/Tools/${tool}.cpp)
	target_link_libraries(${tool} PRIVATE CedarCoreHeadless)
endforeach()

# Check My Circuit's off-main-thread check, many at once while the main thread
# works (the ThreadSanitizer run). Reads its cases with the sync engine's JSON.
add_executable(thread_check ${ROOT}/mac/Tools/thread_check.cpp ${ROOT}/mac/CedarCore/SyncJson.cpp)
target_link_libraries(thread_check PRIVATE CedarCoreHeadless)

# A message from CedarLogic (AppMessage.h): which one is due, and what's refused.
add_executable(message_check ${ROOT}/mac/Tools/message_check.cpp ${ROOT}/mac/CedarCore/AppMessage.cpp ${ROOT}/mac/CedarCore/SyncJson.cpp)
target_include_directories(message_check PRIVATE ${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)

# What an update does (ReleaseNotes.h): the points the Windows and Linux apps show with a new version.
add_executable(notes_check ${ROOT}/mac/Tools/notes_check.cpp ${ROOT}/mac/CedarCore/ReleaseNotes.cpp ${ROOT}/mac/CedarCore/SyncJson.cpp)
target_include_directories(notes_check PRIVATE ${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)

# Asking once more about usage stats after a normal update (CedarStatsAsk.h): when, and what each answer keeps.
add_executable(stats_ask_check ${ROOT}/mac/Tools/stats_ask_check.cpp ${ROOT}/mac/CedarCore/StatsAsk.cpp)
target_include_directories(stats_ask_check PRIVATE ${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)

# What's New in CedarLogic 4.2 (CedarWhatsNew.h): who sees it, once, and its words.
add_executable(whats_new_check ${ROOT}/mac/Tools/whats_new_check.cpp ${ROOT}/mac/CedarCore/WhatsNew.cpp)
target_include_directories(whats_new_check PRIVATE ${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)

if(CL_LIBFUZZER)
	add_executable(fuzz_load_libfuzzer ${ROOT}/mac/Tools/fuzz_load.cpp)
	target_compile_definitions(fuzz_load_libfuzzer PRIVATE CL_LIBFUZZER)
	target_compile_options(fuzz_load_libfuzzer PRIVATE -fsanitize=fuzzer)
	target_link_options(fuzz_load_libfuzzer PRIVATE -fsanitize=fuzzer)
	target_link_libraries(fuzz_load_libfuzzer PRIVATE CedarCoreHeadless)
endif()

# The clipboard's line format, on its own (doctest, as format/ and logic/ use).
include(FetchContent)
FetchContent_Declare(doctest GIT_REPOSITORY https://github.com/doctest/doctest.git GIT_TAG v2.4.11 GIT_SHALLOW 1)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(DOCTEST_NO_INSTALL ON)
FetchContent_MakeAvailable(doctest)
add_executable(test_cmdserialize ${ROOT}/src/gui/tests/test_cmdserialize.cpp ${ROOT}/src/gui/command/cmdSerialize.cpp)
target_include_directories(test_cmdserialize PRIVATE ${ROOT}/include/gui/command ${ROOT}/logic/include)
target_link_libraries(test_cmdserialize PRIVATE doctest::doctest)

enable_testing()
add_test(NAME test_cmdserialize COMMAND test_cmdserialize)
set(GATEDEFS ${ROOT}/res/cl_gatedefs.xml)
file(GLOB FIXTURES ${ROOT}/format/tests/fixtures/*.cdl)
add_test(NAME core_check COMMAND core_check ${GATEDEFS} ${ROOT}/format/tests/fixtures)
add_test(NAME signal_colors_check COMMAND signal_colors_check ${GATEDEFS} ${ROOT}/res/samples/practice.cdl ${ROOT}/format/tests/fixtures/lab6.cdl)
add_test(NAME part_colors_check COMMAND part_colors_check ${GATEDEFS} ${ROOT}/res/samples/practice.cdl ${FIXTURES})
# The side panel's sorts, category order, NAND Only and NOR Only; and every
# example and NAND/NOR exercise template, worked in the engine.
add_test(NAME palette_order_check COMMAND palette_order_check ${GATEDEFS})
add_test(NAME examples_check COMMAND examples_check ${GATEDEFS} ${ROOT}/res/templates)
add_test(NAME message_check COMMAND message_check ${ROOT}/docs/message.json)
add_test(NAME notes_check COMMAND notes_check)
add_test(NAME stats_ask_check COMMAND stats_ask_check)
add_test(NAME whats_new_check COMMAND whats_new_check)
# Search Commands' matching: the one copy (CommandMatch.h) all three apps use, and
# the C interface the Mac calls it through. command_match_one_copy fails if an app
# grows a copy of its own again.
add_executable(command_match_check ${ROOT}/mac/Tools/command_match_check.cpp ${ROOT}/mac/CedarCore/CommandMatch.cpp)
target_include_directories(command_match_check PRIVATE ${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include)
target_compile_definitions(command_match_check PRIVATE CL_HEADLESS)
add_test(NAME command_match_check COMMAND command_match_check)
add_test(NAME command_match_one_copy COMMAND ${CMAKE_COMMAND} -DROOT=${ROOT} -P ${ROOT}/mac/Tools/headless/one-command-match.cmake)
# Every cl_* function stops C++ exceptions at its edge (mac/CedarCore/ApiGuard.h).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
	add_test(NAME api_guard_check COMMAND ${Python3_EXECUTABLE} ${ROOT}/mac/Tools/api-guard.py ${ROOT})
	# And that the check itself still notices a function without the guard.
	add_test(NAME api_guard_selftest COMMAND ${Python3_EXECUTABLE} ${ROOT}/mac/Tools/api-guard-selftest.py)
endif()
add_test(NAME thread_check COMMAND thread_check ${GATEDEFS} ${ROOT}/tests/check-sequential/cases.json 1 4)
# Short fuzz runs, so a regression the long runs found once stays found. The
# workflow runs longer ones as a step of its own.
add_test(NAME fuzz_edit_short COMMAND fuzz_edit ${GATEDEFS} 1 6 200)
add_test(NAME fuzz_load_short COMMAND fuzz_load ${GATEDEFS} 1 2 300 ${FIXTURES})
# Each file a fuzzer once broke (tests/fixtures), opened and checked as it is.
file(GLOB CORPUS ${ROOT}/tests/fixtures/*.cdl ${ROOT}/tests/fixtures/core/*.cdl)
add_test(NAME fuzz_load_corpus COMMAND fuzz_load ${GATEDEFS} 0 0 0 ${CORPUS})
set_tests_properties(fuzz_edit_short PROPERTIES
	ENVIRONMENT "CL_FUZZ_BOTH=1;CL_FUZZ_REACH=1;CL_FUZZ_INVARIANT=1;CL_FUZZ_DUP=1;CL_FUZZ_TREE=1")
