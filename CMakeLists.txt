cmake_minimum_required(VERSION 3.25)
project(Crazy_Error_Asseter)

set(CMAKE_CXX_STANDARD 17)

# Two toolchains: MSVC (x64/x86 Legacy helpers, narrowhost) builds the desktop
# front ends; i686 MinGW builds the Win2000~11 universal CEA.exe launcher plus
# the Relive / ReliveEX lines. Modern is the separate MSVC WinUI 3 vcxproj.
# Everything ships in a single CEA_x.xx.zip.
# CEA_reliveex is the experimental Win95-ME / NT4 line with its own entry point,
# window class and MSLU loader; it never enters the main archive.
if (CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(CEA_ARCH "x86")
else ()
    set(CEA_ARCH "x64")
endif ()
message(STATUS "CEA target architecture: ${CEA_ARCH}")

enable_language(RC)
# windres and rc.exe resolve RCDATA paths relative to the source directory,
# but they use different include switches.
if (MSVC)
    set(CMAKE_RC_FLAGS "/nologo /i\"${CMAKE_CURRENT_SOURCE_DIR}/resources\"")
    # Static CRT (/MT) for Vista/7 compatibility: host Win11 MSVCP140.dll imports
    # GetSystemTimePreciseAsFileTime (Win8+), which breaks legacy.exe on Vista/7.
    # Only narrowhost.exe (inside core/modern/, Win10 1809+) opts into /MD below.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /W1 /D_CRT_SECURE_NO_WARNINGS
            /D_CRT_NONSTDC_NO_DEPRECATE)
else ()
    set(CMAKE_RC_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/resources")
endif ()

# VERSIONINFO macros are generated from resources/version.txt, the single version source; build.ps1 mirrors this for MSBuild.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/version.txt" CEA_VERSION_RAW)
string(STRIP "${CEA_VERSION_RAW}" CEA_VERSION_TEXT)
if (NOT CEA_VERSION_TEXT MATCHES "^[0-9]+(\\.[0-9]+)*([a-zA-Z]+[0-9]*)?$")
    message(FATAL_ERROR "resources/version.txt must contain only a version number")
endif ()
string(REGEX REPLACE "[a-zA-Z]+[0-9]*$" "" CEA_VERSION_NUM "${CEA_VERSION_TEXT}")
string(REPLACE "." ";" CEA_VERSION_PARTS "${CEA_VERSION_NUM}")
list(LENGTH CEA_VERSION_PARTS CEA_VERSION_PART_COUNT)
while (CEA_VERSION_PART_COUNT LESS 4)
    list(APPEND CEA_VERSION_PARTS 0)
    list(LENGTH CEA_VERSION_PARTS CEA_VERSION_PART_COUNT)
endwhile ()
set(CEA_VERSION_QUAD "")
foreach (idx 0 1 2 3)
    list(GET CEA_VERSION_PARTS ${idx} CEA_VERSION_PART)
    if (CEA_VERSION_QUAD STREQUAL "")
        set(CEA_VERSION_QUAD "${CEA_VERSION_PART}")
    else ()
        string(APPEND CEA_VERSION_QUAD ",${CEA_VERSION_PART}")
    endif ()
endforeach ()
string(REPLACE "," "." CEA_VERSION_QUAD_TEXT "${CEA_VERSION_QUAD}")
configure_file(resources/version_info.h.in
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/version_info.h" @ONLY)
foreach (rc_file version_launcher.rc version_legacy.rc version_legacy_x86.rc
        version_relive.rc version_reliveex.rc version_host.rc)
    set_property(SOURCE "resources/${rc_file}" APPEND PROPERTY
            OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/version_info.h")
endforeach ()

# Ninja does not track files included by .rc scripts; depend on every scanned asset so
# appending an avatar or a credit list rebuilds the resource objects (see generate_assets.py).
# CONFIGURE_DEPENDS re-runs CMake when a new YAML/avatar/lang asset appears.
file(GLOB CEA_RC_DEPENDS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/*.yaml"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/avatar/*.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/embedded/*.rgba"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/lang/*.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/*.ttf"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/*.ico"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/version.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/cea.manifest"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/asset_ids.h")
foreach (rc_file resources/cea.rc resources/relive.rc resources/reliveex.rc
        resources/host.rc)
    set_property(SOURCE ${rc_file} APPEND PROPERTY OBJECT_DEPENDS ${CEA_RC_DEPENDS})
endforeach ()
set(CEA_CORE_SOURCES
        src/core/app_paths.cpp
        src/core/app_user_model_id.cpp
        src/core/asset_kinds.cpp
        src/core/aumid_registry.cpp
        src/core/balloon_win.cpp
        src/core/capture_naming.cpp
        src/core/capture_win.cpp
        src/core/compose_pipeline.cpp
        src/core/composite.cpp
        src/core/config.cpp
        src/core/desktop_icon_flow_win.cpp
        src/core/desktop_icons_win.cpp
        src/core/credit_list.cpp
        src/core/dialog_api_win.cpp
        src/core/dialog_host_win.cpp
        src/core/dialog_custom_win.cpp
        src/core/diag_log.cpp
        src/core/dynamic_library.cpp
        src/core/embedded_assets.cpp
        src/core/hotkey.cpp
        src/core/icon_picker_win.cpp
        src/core/image_buffer.cpp
        src/core/locale.cpp
        src/core/main_window.cpp
        src/core/message_loop_win.cpp
        src/core/os_version.cpp
        src/core/single_instance.cpp
        src/core/special_dialog_win.cpp
        src/core/system_language.cpp
        src/core/overlay_select_win.cpp
        src/core/png_writer.cpp
        src/core/screen_grab.cpp
        src/core/text_io.cpp
        src/core/toast_xml.cpp
        src/core/toast_presets.cpp
        src/core/uac_sign.cpp
        src/core/ui_models.cpp
        src/core/win_text.cpp
        src/core/window_capture_win.cpp
)

# core: Win2000-level APIs only.
add_library(cea_core STATIC ${CEA_CORE_SOURCES})
set_target_properties(cea_core PROPERTIES
        CXX_STANDARD 11
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)
target_include_directories(cea_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# The MinGW Relive chain keeps the Win2000-level header view; MSVC's UCRT SDK
# hides CLEARTYPE_QUALITY / GetLayeredWindowAttributes below 0x0501. The MSVC
# bundle targets Vista+, so raising only that toolchain's header view is safe.
if (MSVC)
    set(CEA_CORE_WINNT 0x0601)
else ()
    set(CEA_CORE_WINNT 0x0500)
endif ()
target_compile_definitions(cea_core
        PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN
        PRIVATE _WIN32_WINNT=${CEA_CORE_WINNT} _WIN32_IE=0x0500)

# Builds stage in releases/temp; build.ps1 promotes the bundle into releases/ and removes temp/.
set(CEA_RELEASE_ROOT "${CMAKE_SOURCE_DIR}/releases/temp")
file(MAKE_DIRECTORY "${CEA_RELEASE_ROOT}/core/modern")
file(MAKE_DIRECTORY "${CEA_RELEASE_ROOT}/core/legacy")
file(MAKE_DIRECTORY "${CEA_RELEASE_ROOT}/experimental/core")

function(SetReleaseOutput target dir)
  set_target_properties(${target} PROPERTIES
          RUNTIME_OUTPUT_DIRECTORY "${dir}"
          RUNTIME_OUTPUT_DIRECTORY_DEBUG "${dir}"
          RUNTIME_OUTPUT_DIRECTORY_RELEASE "${dir}"
          RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${dir}"
          RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${dir}")
endfunction()

set(CEA_APP_SOURCES
        src/launcher/main.cpp
        src/win32/app.cpp
        src/win32/dpi.cpp
        src/win32/toast.cpp
        src/win32/task_dialog.cpp
        src/win32/ui_backend_probe.cpp
        src/relive/app.cpp
        src/relive/compat_api.cpp
        src/relive/message_box.cpp)
# i686 libgcc.a imports Vista condition-variable APIs; win2000_compat.cpp redirects the __imp_ thunks.
# Its GCC asm("__imp__...") slots are MinGW-only, so MSVC targets exclude it.
if (CEA_ARCH STREQUAL "x86" AND MINGW)
    set(CEA_COMPAT_SOURCES src/compat/win2000_compat.cpp)
else ()
    set(CEA_COMPAT_SOURCES)
endif ()
set(CEA_WIN32_SOURCES ${CEA_APP_SOURCES} ${CEA_COMPAT_SOURCES} resources/cea.rc)
set(CEA_RELIVE_SOURCES ${CEA_APP_SOURCES} ${CEA_COMPAT_SOURCES} resources/relive.rc)
set(CEA_WIN32_LIBS cea_core user32 gdi32 kernel32 shell32 comctl32 comdlg32
        advapi32 ole32)

if (CEA_ARCH STREQUAL "x86")
    # CEA.exe is the x86 universal entry point; WOW64 lets it dispatch to the x64 front ends.
    add_executable(CEA WIN32 ${CEA_WIN32_SOURCES} resources/version_launcher.rc)
    set_target_properties(CEA PROPERTIES
            OUTPUT_NAME CEA
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF)
    target_compile_definitions(CEA PRIVATE _WIN32_WINNT=0x0601 _WIN32_IE=0x0500)
    target_include_directories(CEA PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    target_link_libraries(CEA PRIVATE ${CEA_WIN32_LIBS})
    SetReleaseOutput(CEA "${CEA_RELEASE_ROOT}")

    # 32-bit Vista~8.1 (and Win10 fallback) cannot run the x64 Legacy front end.
    add_executable(CEA_win32_x86 WIN32 ${CEA_WIN32_SOURCES}
            resources/version_legacy_x86.rc)
    set_target_properties(CEA_win32_x86 PROPERTIES
            OUTPUT_NAME legacy_x86
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF)
    target_compile_definitions(CEA_win32_x86 PRIVATE
            _WIN32_WINNT=0x0601 _WIN32_IE=0x0500 CEA_WIN32_DIRECT=1)
    target_include_directories(CEA_win32_x86 PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    target_link_libraries(CEA_win32_x86 PRIVATE ${CEA_WIN32_LIBS})
    SetReleaseOutput(CEA_win32_x86 "${CEA_RELEASE_ROOT}/core/legacy")

    # The Relive lines stay on i686 MinGW (msvcrt, subsystem 4.0, MSLU slots).
    # relive.exe sits in core/ next to the other front ends so the universal
    # x86 launcher can dispatch Win2000/XP; the experimental Win9x build is
    # staged under experimental/ and stays out of the release archive.
    if (MINGW)
        # Relive targets Win2000/XP: Vista+ APIs are resolved at runtime, so the import table stays Win2000-level.
        add_executable(CEA_relive WIN32 ${CEA_RELIVE_SOURCES} resources/version_relive.rc)
        set_target_properties(CEA_relive PROPERTIES
                OUTPUT_NAME relive
                CXX_STANDARD 11
                CXX_STANDARD_REQUIRED ON
                CXX_EXTENSIONS OFF)
        target_compile_definitions(CEA_relive PRIVATE
                _WIN32_WINNT=0x0601 _WIN32_IE=0x0500 CEA_RELIVE_DIRECT=1)
        target_include_directories(CEA_relive PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
        target_link_libraries(CEA_relive PRIVATE ${CEA_WIN32_LIBS})
        SetReleaseOutput(CEA_relive "${CEA_RELEASE_ROOT}/core")

        # Experimental fourth line: Windows 95/98/ME and NT 4.0. MSLU is loaded
        # explicitly on Win9x; the generated import slots keep W APIs out of the
        # PE import table so the old loader can start the exe.
        add_executable(CEA_reliveex WIN32
                src/reliveex/app.cpp
                src/reliveex/compat_api.cpp
                src/reliveex/message_box.cpp
                src/reliveex/win9x_compat.cpp
                src/reliveex/mslu_imports.cpp
                src/reliveex/main.cpp
                src/compat/win2000_compat.cpp
                resources/reliveex.rc
                resources/version_reliveex.rc)
        set_target_properties(CEA_reliveex PROPERTIES
                OUTPUT_NAME reliveex
                CXX_STANDARD 11
                CXX_STANDARD_REQUIRED ON
                CXX_EXTENSIONS OFF)
        target_compile_definitions(CEA_reliveex PRIVATE
                _WIN32_WINNT=0x0400 _WIN32_IE=0x0400 CEA_RELIVEEX_DIRECT=1)
        target_include_directories(CEA_reliveex PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
        # mslu_imports.cpp defines every W __imp_ thunk core needs, so the exe has
        # no W API in its import table and unicows.dll is never a load dependency.
        target_link_libraries(CEA_reliveex PRIVATE ${CEA_WIN32_LIBS})
        SetReleaseOutput(CEA_reliveex "${CEA_RELEASE_ROOT}/experimental/core")
    endif ()
else ()
    add_executable(CEA_win32 WIN32 ${CEA_WIN32_SOURCES} resources/version_legacy.rc)
    set_target_properties(CEA_win32 PROPERTIES
            OUTPUT_NAME legacy
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF)
    target_compile_definitions(CEA_win32 PRIVATE
            _WIN32_WINNT=0x0601 _WIN32_IE=0x0500 CEA_WIN32_DIRECT=1)
    target_include_directories(CEA_win32 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    target_link_libraries(CEA_win32 PRIVATE ${CEA_WIN32_LIBS})
    SetReleaseOutput(CEA_win32 "${CEA_RELEASE_ROOT}/core/legacy")
endif ()

if (CEA_ARCH STREQUAL "x64")
    add_executable(CEA_dialog_host WIN32
            src/host/main.cpp
            resources/host.rc
            resources/version_host.rc)
    set_target_properties(CEA_dialog_host PROPERTIES
            OUTPUT_NAME narrowhost
            CXX_STANDARD 11
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF)
    target_compile_definitions(CEA_dialog_host PRIVATE
            UNICODE _UNICODE
            _WIN32_WINNT=0x0601
            _WIN32_IE=0x0500)
    target_include_directories(CEA_dialog_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    set_target_properties(CEA_dialog_host PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    target_link_libraries(CEA_dialog_host PRIVATE
            user32 shell32 comctl32 shlwapi msi wtsapi32)
    SetReleaseOutput(CEA_dialog_host "${CEA_RELEASE_ROOT}/core/modern")
endif ()

if (CEA_ARCH STREQUAL "x86")
    add_executable(CEA_privilege_host WIN32
            src/host/privilege_main.cpp
            resources/privilege_host.rc
            resources/version_privilege_host.rc)
    set_target_properties(CEA_privilege_host PROPERTIES
            OUTPUT_NAME privilegehost
            CXX_STANDARD 11
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF)
    target_compile_definitions(CEA_privilege_host PRIVATE
            UNICODE _UNICODE
            _WIN32_WINNT=0x0601
            _WIN32_IE=0x0500)
    target_include_directories(CEA_privilege_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    target_link_libraries(CEA_privilege_host PRIVATE user32 shell32)
    SetReleaseOutput(CEA_privilege_host "${CEA_RELEASE_ROOT}/core/legacy")
endif ()

# x86 builds are fully static with a low PE subsystem version for the Win2000 loader.
if (MINGW)
    if (CEA_ARCH STREQUAL "x86")
        set(CEA_LINK_OPTIONS -static
                # An unstripped MinGW -static launcher keeps a large symbol
                # table appended to the PE, flagged as "overlay" by AV engines.
                # Release-only so debug builds keep their symbols.
                $<$<CONFIG:Release>:-s>
                -Wl,--major-os-version=4,--minor-os-version=0
                -Wl,--major-subsystem-version=4,--minor-subsystem-version=0)
    else ()
        # Same reason for the x64 MinGW binaries (legacy.exe / narrowhost.exe).
        set(CEA_LINK_OPTIONS -static-libgcc -static-libstdc++
                $<$<CONFIG:Release>:-s>)
    endif ()
    foreach(t CEA CEA_win32 CEA_win32_x86 CEA_relive CEA_reliveex CEA_dialog_host CEA_privilege_host)
        if (TARGET ${t})
            target_link_options(${t} PRIVATE ${CEA_LINK_OPTIONS})
        endif ()
    endforeach ()
endif ()

if (MSVC)
    # Use wWinMain() in WIN32 executables for the standard GUI entry point;
    # /MANIFEST:NO stops MSBuild from merging its own generated manifest with
    # the RT_MANIFEST already embedded by resources/*.rc (CVT1100 otherwise).
    # Do NOT enable /GL / /LTCG: MSVC v145 LTCG emitted unconditional AVX
    # instructions (vpxor) that raise 0xC000001D on Windows Vista SP2 (no OS XSAVE).
    foreach(t CEA CEA_win32 CEA_win32_x86 CEA_dialog_host CEA_privilege_host)
        if (TARGET ${t})
            target_link_options(${t} PRIVATE
                    "/MANIFEST:NO"
                    $<$<CONFIG:Release>:/OPT:REF>
                    $<$<CONFIG:Release>:/OPT:ICF>)
        endif ()
    endforeach ()
endif ()