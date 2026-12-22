# CedarLogic for Linux (native): a GTK 3 front end on the same C++ engine the
# wx app and the native Mac app use. A project of its own, apart from the main
# CMake build (which builds the wx app):
#
#   cmake -S linux -B linux/build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build linux/build
#
# Drawing is Cairo on the processor, so nothing here needs OpenGL.
cmake_minimum_required(VERSION 3.16)
project(CedarLogicNative VERSION 4.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

find_package(PkgConfig REQUIRED)
# Pango only for circuit labels the label face can't draw alone (CairoScene).
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo cairo-ft fontconfig freetype2 pangocairo)
# Sync (docs/SYNC.md): libcrypto for the hashes and AES-GCM (no TLS from OpenSSL is used:
# the curl program does the talking), GIO for deflate and the files.
find_package(OpenSSL REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)

# ---- The engine --------------------------------------------------------------
# The model, drawing, routing and loading/saving, shared with the wx app; the
# editing commands (minus the two that manage wx tabs); the logic engine; the
# file format library; and CedarCore, the plain C interface the apps call.
file(GLOB CL_COMMANDS "${ROOT}/src/gui/command/*.cpp")
list(FILTER CL_COMMANDS EXCLUDE REGEX "cmd(AddTab|DeleteTab)\\.cpp$")
file(GLOB CL_LOGIC "${ROOT}/logic/src/*.cpp")
file(GLOB CL_CEDARCORE "${ROOT}/mac/CedarCore/*.cpp")
list(FILTER CL_CEDARCORE EXCLUDE REGEX "CGScene\\.cpp$")
# Classroom (docs/CLASSROOM.md) is not in this app yet (it is out of 0.4) and
# nothing else in the engine calls it, so its files stay out of the build.
list(FILTER CL_CEDARCORE EXCLUDE REGEX "/Classroom[^/]*\\.cpp$")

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
	CedarCore/CairoScene.cpp
)
target_compile_definitions(CedarCore PUBLIC CL_NO_WX _PRODUCTION_)
target_include_directories(CedarCore PUBLIC
	${ROOT}/include ${ROOT}/include/gui ${ROOT}/include/gui/command ${ROOT}/logic/include ${ROOT}/format
	${ROOT}/mac/CedarCore ${ROOT}/mac/CedarCore/include ${CMAKE_CURRENT_SOURCE_DIR}/CedarCore)
target_compile_options(CedarCore PRIVATE -Wno-deprecated-declarations)
target_link_libraries(CedarCore PUBLIC PkgConfig::CAIRO)

# Signed preview updates, shared with the Windows app: the signature check,
# its checks (verify_check) and CL_BUILD_TIME.
include("${ROOT}/update-signing/UpdateSigning.cmake")

# ---- The app -------------------------------------------------------------------
option(CL_BUILD_APP "Build the GTK app" ON)
if(CL_BUILD_APP)
	pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
	file(GLOB CL_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/App/*.cpp")
	add_executable(CedarLogic ${CL_APP_SOURCES})
	target_link_libraries(CedarLogic PRIVATE CedarCore PkgConfig::GTK3)
	execute_process(COMMAND git -C "${ROOT}" rev-parse HEAD
	                OUTPUT_VARIABLE CL_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE
	                RESULT_VARIABLE CL_GIT_RC ERROR_QUIET)
	if(NOT CL_GIT_RC EQUAL 0 OR CL_GIT_COMMIT STREQUAL "")
		set(CL_GIT_COMMIT "unknown")
	endif()
	# The build number, as the Mac's (mac/build.sh) and Windows': the commit
	# count. Usage stats send it (docs/PRIVACY.md); CI checks out the whole
	# history for it (a shallow copy counts 1).
	execute_process(COMMAND git -C "${ROOT}" rev-list --count HEAD
	                OUTPUT_VARIABLE CL_BUILD_NUMBER OUTPUT_STRIP_TRAILING_WHITESPACE
	                RESULT_VARIABLE CL_BUILD_NUMBER_RC ERROR_QUIET)
	if(NOT CL_BUILD_NUMBER_RC EQUAL 0 OR NOT CL_BUILD_NUMBER MATCHES "^[0-9]+$")
		set(CL_BUILD_NUMBER 0)
	endif()
	target_compile_definitions(CedarLogic PRIVATE CL_VERSION="${PROJECT_VERSION}" CL_GIT_COMMIT="${CL_GIT_COMMIT}" CL_BUILD_TIME=${CL_BUILD_TIME}LL
	                           CL_BUILD_NUMBER=${CL_BUILD_NUMBER})
	# Crash reports (App/CrashReports.h): sentry-native, built by CI into a folder of its own
	# (CL_SENTRY_DIR, its install prefix; .github/workflows/linux-native.yml; the environment's
	# SENTRY_NATIVE_DIR also counts, so the packaging scripts pick it up), static, never kept in git.
	# Without it the app builds the same, with crash reports "not in this build". The address is
	# the Mac's (mac/build.sh SENTRY_DSN): one Sentry project for every platform.
	set(CL_SENTRY_DIR "$ENV{SENTRY_NATIVE_DIR}" CACHE PATH "sentry-native's install prefix (crash reports); empty: none")
	set(CL_SENTRY_DSN "https://36b411e83b623ea3bc3a7bc6fda107a0@o4512167663239168.ingest.us.sentry.io/4512167685849088"
	    CACHE STRING "Where crash reports go")
	if(CL_SENTRY_DIR)
		find_package(sentry CONFIG REQUIRED PATHS "${CL_SENTRY_DIR}" NO_DEFAULT_PATH)
		target_link_libraries(CedarLogic PRIVATE sentry::sentry)
		target_compile_definitions(CedarLogic PRIVATE CL_SENTRY=1 CL_SENTRY_DSN="${CL_SENTRY_DSN}")
		# Line numbers for the symbols CI keeps (the .deb and AppImage are stripped).
		target_compile_options(CedarLogic PRIVATE -g1)
		message(STATUS "Crash reports: sentry-native from ${CL_SENTRY_DIR}")
	endif()
	# Updates are signed (update-signing/UpdateSignature.h).
	target_link_libraries(CedarLogic PRIVATE cl_updatesig)
	set(CL_FEEDBACK_URL "https://cedarlogic.netlify.app" CACHE STRING "Where Send Feedback sends to")
	set(CL_FEEDBACK_KEY "96611596304230a4c3c21e22b1b3e523" CACHE STRING "Sent with feedback so the site knows it's from the app")
	target_compile_definitions(CedarLogic PRIVATE CL_FEEDBACK_URL="${CL_FEEDBACK_URL}" CL_FEEDBACK_KEY="${CL_FEEDBACK_KEY}")
	find_package(Threads REQUIRED)
	target_link_libraries(CedarLogic PRIVATE Threads::Threads OpenSSL::Crypto PkgConfig::GIO ${CMAKE_DL_LIBS})
	target_compile_options(CedarLogic PRIVATE -Wall -Wno-deprecated-declarations -Wno-missing-field-initializers)
	set_target_properties(CedarLogic PROPERTIES OUTPUT_NAME cedarlogic)

	include(GNUInstallDirs)
	install(TARGETS CedarLogic RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
	# LaunchIcon.png: the Mac's launch icon, whose art lines up with the intro's circuit (App/Intro.h).
	install(FILES ${ROOT}/res/cl_gatedefs.xml res/cedarlogic.png ${ROOT}/res/FirstLaunch.wav ${ROOT}/mac/App/LaunchIcon.png
	        DESTINATION ${CMAKE_INSTALL_DATADIR}/CedarLogic)
	install(DIRECTORY ${ROOT}/res/help ${ROOT}/res/samples ${ROOT}/res/templates DESTINATION ${CMAKE_INSTALL_DATADIR}/CedarLogic)
	install(FILES res/cedarlogic.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
	install(FILES res/cedarlogic.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
	install(FILES res/cedarlogic-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
endif()

# ---- The checks (no window needed) -------------------------------------------
option(CL_BUILD_TOOLS "Build the headless check tools" ON)
if(CL_BUILD_TOOLS)
	foreach(t render_png sim_check edit_check save_check tt_check cl_check clock_check examples_check register_check mistakes_check signal_colors_check part_colors_check palette_order_check)
		if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tools/${t}.cpp")
			add_executable(${t} Tools/${t}.cpp)
		else()
			add_executable(${t} ${ROOT}/mac/Tools/${t}.cpp)
		endif()
		target_link_libraries(${t} PRIVATE CedarCore)
	endforeach()
	# Build from Formula's planner (mac/CedarCore/Formula.cpp, in CedarCore).
	add_executable(formula_check Tools/formula_check.cpp)
	target_link_libraries(formula_check PRIVATE CedarCore)
	# Sync's checks with the hooks the app uses (App/SyncPlatform.cpp: libcrypto, GIO's zlib and
	# the curl program): the engine's self-test, the curl program's use, two libraries syncing.
	find_package(Threads REQUIRED)
	add_executable(sync_check Tools/sync_check.cpp App/SyncPlatform.cpp App/Keyring.cpp)
	target_include_directories(sync_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/App)
	target_compile_definitions(sync_check PRIVATE CL_VERSION="${PROJECT_VERSION}")
	target_link_libraries(sync_check PRIVATE CedarCore OpenSSL::Crypto PkgConfig::GIO Threads::Threads ${CMAKE_DL_LIBS})
endif()
