add_library(branch_truce_controller STATIC Application.cpp Application.h AppPaths.cpp AppPaths.h Appearance.cpp Appearance.h
    ChoicePreviewFlow.cpp ChoicePreviewFlow.h CommandFeedback.cpp CommandFeedback.h CommandGuard.cpp CommandGuard.h
    EngineText.cpp EngineText.h FileCommands.cpp FileCommands.h FileNavigator.cpp FileNavigator.h
    FilePresentation.cpp FilePresentation.h FileStates.h MergetoolStatus.cpp MergetoolStatus.h
    NavigationTargets.cpp NavigationTargets.h ComparisonPresentation.cpp ComparisonPresentation.h TextPositions.h SelectedFile.cpp SelectedFile.h Selection.cpp Selection.h
    SessionCompletion.cpp SessionCompletion.h SessionHandoff.cpp SessionHandoff.h SessionModel.cpp SessionModel.h
    ResultEditorAdapter.cpp ResultEditorAdapter.h TextChange.cpp TextChange.h
    SessionLoader.cpp SessionLoader.h StartupReport.cpp StartupReport.h Translations.cpp Translations.h QtText.h
    RevisionWorkers.h
    WordDifferenceDecorations.cpp WordDifferenceDecorations.h)
qt_add_qml_module(branch_truce_controller
    URI BranchTruce.App VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/BranchTruce/App"
    SOURCES ComparisonPresentation.h SelectedFile.h Selection.h SessionModel.h FileStates.h CommandFeedback.h FileCommands.h
        SessionCompletion.h MergetoolStatus.h ResultEditorAdapter.h SessionLoader.h FileNavigator.h
        ChoicePreviewFlow.h)
set_target_properties(branch_truce_controller PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
target_include_directories(branch_truce_controller PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(branch_truce_controller PUBLIC Qt6::Core Qt6::Network Qt6::Qml Qt6::Quick
    branch_truce_core branch_truce_git branch_truce_recovery branch_truce_session
    branch_truce_publication branch_truce_mergetool branch_truce_highlighting
    PRIVATE Qt6::QuickControls2 branch_truce_storage branch_truce_build_info branch_truce_build_options)
# Message catalogs, compiled and embedded under :/branch-truce/i18n. The English
# catalog holds only the plural forms of numerus messages; installTranslations
# loads it first and the user's language over it. After adding or changing a
# numerus message, refresh it from the repository root with
#   lupdate -pluralonly -no-obsolete -locations none -target-language en src -ts src/app/translations/branch-truce_en.ts
# and give each new message its English singular and plural forms.
qt_add_translations(branch_truce_controller
    TS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/translations/branch-truce_en.ts"
    RESOURCE_PREFIX "/branch-truce/i18n")
# The UI module imports the controller module, and the executable owns both plugins.
add_subdirectory("${PROJECT_SOURCE_DIR}/src/ui" "${PROJECT_BINARY_DIR}/src/ui")
qt_add_executable(branch-truce main.cpp)
# Widgets for QApplication, which the org.kde.desktop style draws through.
target_link_libraries(branch-truce PRIVATE branch_truce_controller branch_truce_uiplugin Qt6::Widgets
    Qt6::Qml Qt6::Quick Qt6::QuickControls2 branch_truce_build_options)
target_compile_definitions(branch-truce PRIVATE BRANCH_TRUCE_APP_ID="${BRANCH_TRUCE_APP_ID}")
# The window icon main falls back to when the icon theme has no application icon.
# It is compiled in, so installed runs never look at the source tree.
set(_branch_truce_symbol "${PROJECT_SOURCE_DIR}/assets/branding/svg/for-light/branch-truce-symbol.svg")
set_source_files_properties("${_branch_truce_symbol}" PROPERTIES QT_RESOURCE_ALIAS branch-truce-symbol.svg)
qt_add_resources(branch-truce branch_truce_window_icon PREFIX "/branch-truce/icons" FILES "${_branch_truce_symbol}")

# Outside Linux there is no freedesktop icon theme. The controller library carries the Breeze icons
# the app shows as the "breeze" theme under :/icons, and selectIconThemes() (Appearance.cpp) selects
# them, so the app and the tests that link the library use the same theme. The app carries its own
# icon under :/branch-truce/icons. The icon names are the ones the ui.theme-icons test checks. Linux
# uses the system theme.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include("${PROJECT_SOURCE_DIR}/cmake/BranchTruceBreezeIcons.cmake")
    branch_truce_breeze_icons_dir(_branch_truce_breeze_theme "${CMAKE_CURRENT_BINARY_DIR}/breeze-download")
    file(GLOB _branch_truce_icon_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/ui/*.qml")
    list(APPEND _branch_truce_icon_sources "${CMAKE_CURRENT_SOURCE_DIR}/FilePresentation.cpp")
    list(JOIN _branch_truce_icon_sources "|" _branch_truce_icon_files)
    set(_branch_truce_collect_icons "${PROJECT_SOURCE_DIR}/tests/app/CollectIconNames.cmake")
    set(_branch_truce_icon_names "${CMAKE_CURRENT_BINARY_DIR}/breeze-icon-names.txt")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${_branch_truce_icon_names}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DQML_FILES=${_branch_truce_icon_files}" -P "${_branch_truce_collect_icons}"
        COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${_branch_truce_icon_sources} "${_branch_truce_collect_icons}")
    set(_branch_truce_breeze_stage "${CMAKE_CURRENT_BINARY_DIR}/breeze-icons")
    branch_truce_stage_breeze_icons(_branch_truce_breeze_files
        NAMES_FILE "${_branch_truce_icon_names}"
        ICONS_DIR "${_branch_truce_breeze_theme}"
        OUTPUT_DIR "${_branch_truce_breeze_stage}")
    qt_add_resources(branch_truce_controller branch_truce_breeze_icons PREFIX "/icons/breeze"
        BASE "${_branch_truce_breeze_stage}" FILES ${_branch_truce_breeze_files})
    set(_branch_truce_app_icon
        "${PROJECT_SOURCE_DIR}/assets/branding/platform/linux/hicolor/scalable/apps/${BRANCH_TRUCE_APP_ID}.svg")
    qt_add_resources(branch-truce branch_truce_app_icon PREFIX "/branch-truce/icons"
        BASE "${PROJECT_SOURCE_DIR}/assets/branding/platform/linux/hicolor/scalable/apps"
        FILES "${_branch_truce_app_icon}")
endif()

# macOS: build "Branch Truce.app". The executable is "Branch Truce.app/Contents/MacOS/Branch Truce";
# Linux keeps bin/branch-truce. TARGET_FILE names the executable in the bundle, so tests still run it.
if(APPLE)
    # LSMinimumSystemVersion is the deployment target. The build host's version would make the app
    # refuse older Macs, so a build without a target fails. CMake also takes MACOSX_DEPLOYMENT_TARGET
    # from the environment when the cache has no value.
    if(CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
        message(FATAL_ERROR "Set the macOS deployment target: -DCMAKE_OSX_DEPLOYMENT_TARGET=<version> "
            "(packaging/macos/ci-build.sh passes the one of the Craft Qt).")
    endif()
    # configure_file reads this variable from the scope of this directory.
    set(BRANCH_TRUCE_MACOS_MINIMUM_VERSION "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    set(_branch_truce_icns "${CMAKE_CURRENT_BINARY_DIR}/macos/branch-truce.icns")
    set_target_properties(branch-truce PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME "Branch Truce"
        MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/cmake/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${BRANCH_TRUCE_APP_ID}"
        MACOSX_BUNDLE_BUNDLE_NAME "Branch Truce"
        # CFBundleShortVersionString and CFBundleVersion take MAJOR.MINOR.PATCH only.
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_LONG_VERSION_STRING "${BRANCH_TRUCE_RESOLVED_VERSION}"
        MACOSX_BUNDLE_ICON_FILE branch-truce.icns)
    # The run path to the frameworks that macdeployqt copies into the bundle.
    set_property(TARGET branch-truce APPEND PROPERTY INSTALL_RPATH "@executable_path/../Frameworks")

    # The .icns is made at build time from the app SVG, so no binary icon is committed.
    find_program(BRANCH_TRUCE_SIPS sips REQUIRED)
    find_program(BRANCH_TRUCE_ICONUTIL iconutil REQUIRED)
    find_program(BRANCH_TRUCE_RSVG_CONVERT rsvg-convert)
    find_program(BRANCH_TRUCE_QLMANAGE qlmanage)
    set(_branch_truce_app_svg
        "${PROJECT_SOURCE_DIR}/assets/branding/platform/linux/hicolor/scalable/apps/${BRANCH_TRUCE_APP_ID}.svg")
    if(BRANCH_TRUCE_RSVG_CONVERT)
        set(_branch_truce_icon_renderer "-DRSVG_CONVERT=${BRANCH_TRUCE_RSVG_CONVERT}")
    elseif(BRANCH_TRUCE_QLMANAGE)
        set(_branch_truce_icon_renderer "-DQLMANAGE=${BRANCH_TRUCE_QLMANAGE}")
    else()
        message(FATAL_ERROR "The macOS icon needs rsvg-convert or qlmanage to render ${_branch_truce_app_svg}.")
    endif()
    add_custom_command(OUTPUT "${_branch_truce_icns}"
        COMMAND "${CMAKE_COMMAND}"
            "-DSVG=${_branch_truce_app_svg}"
            "-DOUTPUT=${_branch_truce_icns}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/macos/icon"
            "-DSIPS=${BRANCH_TRUCE_SIPS}"
            "-DICONUTIL=${BRANCH_TRUCE_ICONUTIL}"
            "${_branch_truce_icon_renderer}"
            -P "${PROJECT_SOURCE_DIR}/cmake/BranchTruceMacIcon.cmake"
        DEPENDS "${_branch_truce_app_svg}" "${PROJECT_SOURCE_DIR}/cmake/BranchTruceMacIcon.cmake"
        COMMENT "Making branch-truce.icns from ${BRANCH_TRUCE_APP_ID}.svg"
        VERBATIM)
    set_source_files_properties("${_branch_truce_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(branch-truce PRIVATE "${_branch_truce_icns}")
endif()
# On macOS the bundle goes to the top of the install prefix.
install(TARGETS branch-truce RUNTIME DESTINATION "${KDE_INSTALL_BINDIR}" BUNDLE DESTINATION .)
