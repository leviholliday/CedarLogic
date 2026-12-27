# CedarLogic for Windows (native): plain Win32 and Direct2D on the same C++
# engine the Mac and Linux apps use. A project of its own, apart from the main
# CMake build (which builds the wx app):
#
#   cmake -S windows -B windows/build -A x64
#   cmake --build windows/build --config Release
#
# Everything it needs comes with Windows (Direct2D, DirectWrite, WIC, the
# common controls): no wxWidgets, no Skia, nothing to download.
cmake_minimum_required(VERSION 3.16)
project(CedarLogicWindows VERSION 4.1.1 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()
# One self-contained exe: the C++ runtime inside it, so there's no Visual C++
# Redistributable to install first.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

# ---- The engine --------------------------------------------------------------
# The model, drawing, routing and loading/saving, shared with the wx app; the
# editing commands (minus the two that manage wx tabs); the logic engine; the
# file format library; and CedarCore, the plain C interface the apps call.
file(GLOB CL_COMMANDS "${ROOT}/src/gui/command/*.cpp")
list(FILTER CL_COMMANDS EXCLUDE REGEX "cmd(AddTab|DeleteTab)\\.cpp$")
file(GLOB CL_LOGIC "${ROOT}/logic/src/*.cpp")
file(GLOB CL_CEDARCORE "${ROOT}/mac/CedarCore/*.cpp")
# CGScene is the Mac's; the classroom (CLASSROOM.md) isn't in the Windows app.
list(FILTER CL_CEDARCORE EXCLUDE REGEX "(CGScene|Classroom[A-Za-z]*)\\.cpp$")

add_library(CedarCore STATIC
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
	CedarCore/D2DScene.cpp
)
target_compile_definitions(CedarCore PUBLIC CL_NO_WX _PRODUCTION_ UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
	_WIN32_WINNT=0x0A00 WINVER=0x0A00 _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
target_include_directories(CedarCore PUBLIC
	${ROOT}/include ${ROOT}/include/gui ${ROOT}/include/gui/command ${ROOT}/logic/include ${ROOT}/format
	${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include ${CMAKE_CURRENT_SOURCE_DIR}/CedarCore)
target_link_libraries(CedarCore PUBLIC d2d1 dwrite)
if(MSVC)
	# Sources are UTF-8; /bigobj for the long command files; big stacks are
	# normal in the router.
	target_compile_options(CedarCore PUBLIC /utf-8 /bigobj /EHsc /W3 /wd4244 /wd4267 /wd4305 /wd4996 /wd4018 /wd4101)
	# Debug information for the .pdb (the app's link step makes it): crash
	# stacks by name in --session-check.
	target_compile_options(CedarCore PUBLIC $<$<CONFIG:Release>:/Zi>)
else()
	target_compile_options(CedarCore PRIVATE -Wno-deprecated-declarations)
endif()

# Signed preview updates, shared with the Linux app: the signature check,
# its checks (verify_check) and CL_BUILD_TIME.
include("${ROOT}/update-signing/UpdateSigning.cmake")

# ---- The app -------------------------------------------------------------------
option(CL_BUILD_APP "Build the app" ON)
if(CL_BUILD_APP)
	# Every App/*.cpp, DragLog.cpp included (--drag-log, --drag-selftest:
	# windows/DRAG-DIAGNOSIS.md; it uses winmm's timeBeginPeriod, linked below).
	# Re-run the configure step after adding a file, as the list is made then.
	file(GLOB CL_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/App/*.cpp")
	set(CL_ICON "${ROOT}/res/icon.ico")
	set(CL_DOC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/CedarLogicDocument.ico")
	set(CL_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/res/CedarLogic.manifest")
	set(CL_LAUNCH_ICON "${ROOT}/mac/App/LaunchIcon.png")
	set(CL_LAUNCH_SOUND "${ROOT}/res/FirstLaunch.wav")
	configure_file(res/CedarLogic.rc.in "${CMAKE_CURRENT_BINARY_DIR}/CedarLogic.rc" @ONLY)
	add_executable(CedarLogic WIN32 ${CL_APP_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/CedarLogic.rc")
	target_include_directories(CedarLogic PRIVATE App)
	target_link_libraries(CedarLogic PRIVATE CedarCore windowscodecs ole32 comctl32 comdlg32 shell32 shlwapi dwmapi uxtheme winhttp winmm imm32 dxguid uuid gdi32 user32 bcrypt crypt32 oleacc oleaut32)
	execute_process(COMMAND git -C "${ROOT}" rev-parse HEAD
	                OUTPUT_VARIABLE CL_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE
	                RESULT_VARIABLE CL_GIT_RC ERROR_QUIET)
	if(NOT CL_GIT_RC EQUAL 0 OR CL_GIT_COMMIT STREQUAL "")
		set(CL_GIT_COMMIT "unknown")
	endif()
	# The build number, as the Mac's (mac/build.sh): the commit count. Usage
	# stats send it (docs/PRIVACY.md); CI checks out the whole history for it.
	execute_process(COMMAND git -C "${ROOT}" rev-list --count HEAD
	                OUTPUT_VARIABLE CL_BUILD_NUMBER OUTPUT_STRIP_TRAILING_WHITESPACE
	                RESULT_VARIABLE CL_BUILD_NUMBER_RC ERROR_QUIET)
	if(NOT CL_BUILD_NUMBER_RC EQUAL 0 OR NOT CL_BUILD_NUMBER MATCHES "^[0-9]+$")
		set(CL_BUILD_NUMBER 0)
	endif()
	# Crash reports (App/CrashReports.h): sentry-native, built by CI into a
	# folder of its own (CL_SENTRY_DIR, its install prefix; .github/workflows/
	# windows-native.yml), never kept in git. Without it the app builds the
	# same, with crash reports "not in this build". The address is the Mac's
	# (mac/build.sh SENTRY_DSN): one Sentry project for every platform.
	set(CL_SENTRY_DIR "" CACHE PATH "sentry-native's install prefix (crash reports); empty: none")
	set(CL_SENTRY_DSN "https://36b411e83b623ea3bc3a7bc6fda107a0@o4512167663239168.ingest.us.sentry.io/4512167685849088"
	    CACHE STRING "Where crash reports go")
	# Where Send Feedback goes, and the key that tells the site it's from the app.
	set(CL_FEEDBACK_URL "https://cedarlogic.netlify.app" CACHE STRING "Where Send Feedback sends to")
	set(CL_FEEDBACK_KEY "96611596304230a4c3c21e22b1b3e523" CACHE STRING "Sent with feedback so the site knows it's from the app")
	target_compile_definitions(CedarLogic PRIVATE CL_VERSION="${PROJECT_VERSION}" CL_GIT_COMMIT="${CL_GIT_COMMIT}"
	                           CL_FEEDBACK_URL="${CL_FEEDBACK_URL}" CL_FEEDBACK_KEY="${CL_FEEDBACK_KEY}" CL_BUILD_TIME=${CL_BUILD_TIME}LL
	                           CL_BUILD_NUMBER=${CL_BUILD_NUMBER})
	if(CL_SENTRY_DIR)
		find_package(sentry CONFIG REQUIRED PATHS "${CL_SENTRY_DIR}" NO_DEFAULT_PATH)
		target_link_libraries(CedarLogic PRIVATE sentry::sentry)
		target_compile_definitions(CedarLogic PRIVATE CL_SENTRY=1 CL_SENTRY_DSN="${CL_SENTRY_DSN}")
		message(STATUS "Crash reports: sentry-native from ${CL_SENTRY_DIR}")
	endif()
	# Updates are signed (update-signing/UpdateSignature.h).
	target_link_libraries(CedarLogic PRIVATE cl_updatesig)
	if(MSVC)
		# The manifest is in the resources (res/CedarLogic.manifest).
		target_link_options(CedarLogic PRIVATE /MANIFEST:NO)
		# A .pdb beside the exe (not shipped), so a crash in --session-check
		# prints its stack by name; the exe itself stays as optimized as before.
		target_link_options(CedarLogic PRIVATE $<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
	else()
		target_link_options(CedarLogic PRIVATE -municode -static)
	endif()
endif()

# ---- The engine's checks -----------------------------------------------------------
# The Mac app's headless checks (mac/Tools), drawing with Direct2D here.
option(CL_BUILD_TOOLS "Build the engine's checks" ON)
if(CL_BUILD_TOOLS)
	foreach(tool render_png sim_check edit_check save_check tt_check cl_check part_check lock_check clock_check register_check mistakes_check examples_check check_seq pagelinks_check signal_colors_check part_colors_check palette_order_check)
		add_executable(${tool} ${ROOT}/mac/Tools/${tool}.cpp)
		target_include_directories(${tool} PRIVATE ${ROOT}/mac/Tools)
		target_link_libraries(${tool} PRIVATE CedarCore windowscodecs ole32)
		if(NOT MSVC)
			target_link_options(${tool} PRIVATE -static)
		endif()
	endforeach()
endif()
