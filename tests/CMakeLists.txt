add_executable(branch_truce_core_smoke core/BuildSmoke.cpp)
target_compile_definitions(branch_truce_core_smoke PRIVATE
    BRANCH_TRUCE_EXPECTED_VERSION="${BRANCH_TRUCE_RESOLVED_VERSION}")
target_link_libraries(branch_truce_core_smoke PRIVATE branch_truce_build_info branch_truce_build_options)
add_test(NAME core.build-smoke COMMAND branch_truce_core_smoke)
add_test(NAME core.version-resolution
    COMMAND "${CMAKE_COMMAND}"
        "-DBRANCH_TRUCE_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/version-tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/core/VersionTests.cmake")
add_test(NAME core.include-boundary
    COMMAND "${CMAKE_COMMAND}" "-DCORE_DIR=${PROJECT_SOURCE_DIR}/src/core"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/core/IncludeBoundaryTests.cmake")
set_tests_properties(core.include-boundary PROPERTIES TIMEOUT 30 LABELS unit)
add_test(NAME app.layer-boundary
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}/src"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/app/LayerBoundaryTests.cmake")
set_tests_properties(app.layer-boundary PROPERTIES TIMEOUT 30 LABELS unit)
add_test(NAME core.native-version
    COMMAND "${CMAKE_COMMAND}"
        "-DBRANCH_TRUCE_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/core/NativeVersionTests.cmake")
# Skipped, not passed, on a host with none of dpkg, rpm and vercmp to check the order.
set_tests_properties(core.native-version PROPERTIES TIMEOUT 60 LABELS unit SKIP_REGULAR_EXPRESSION "SKIPPED: ")
# Fixture supervision stays Qt-free, independently of the engine's cases.
add_executable(branch_truce_fixture_process_tests fixtures/FixtureProcessTests.cpp)
# storage/Pipe.h is header-only and Qt-free.
target_include_directories(branch_truce_fixture_process_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(branch_truce_fixture_process_tests PRIVATE branch_truce_build_options)
add_test(NAME fixtures.process COMMAND branch_truce_fixture_process_tests)
set_tests_properties(fixtures.process PROPERTIES TIMEOUT 60 LABELS unit)
# Engine unit tests: one executable per source file, Qt-free and without a display.
function(branch_truce_add_core_test name source)
    string(REPLACE "." "_" target "branch_truce_${name}_tests")
    string(REPLACE "-" "_" target "${target}")
    add_executable(${target} ${source})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${target} PRIVATE branch_truce_core branch_truce_build_options)
    add_test(NAME core.${name} COMMAND ${target})
    set_tests_properties(core.${name} PROPERTIES TIMEOUT 60 LABELS unit)
endfunction()
branch_truce_add_core_test(file-session core/FileSessionTests.cpp)
branch_truce_add_core_test(conflict-markers core/ConflictMarkersTests.cpp)
branch_truce_add_core_test(correspondence core/CorrespondenceTests.cpp)
branch_truce_add_core_test(line-alignment core/LineAlignmentTests.cpp)
branch_truce_add_core_test(alignment-limits core/AlignmentLimitsTests.cpp)
branch_truce_add_core_test(editing-commands core/EditingCommandsTests.cpp)
branch_truce_add_core_test(combinations core/CombinationTests.cpp)
branch_truce_add_core_test(bulk-editing core/BulkEditingTests.cpp)
branch_truce_add_core_test(marker-editing core/MarkerEditingTests.cpp)
branch_truce_add_core_test(diff3-editing core/Diff3EditingTests.cpp)
branch_truce_add_core_test(conflict-sweep core/ConflictSweepTests.cpp)
branch_truce_add_core_test(large-merge core/LargeMergeTests.cpp)
branch_truce_add_core_test(block-resolution core/BlockResolutionTests.cpp)
branch_truce_add_core_test(whole-lockfile-merge core/WholeLockfileMergeTests.cpp)
branch_truce_add_core_test(resource-limits core/ResourceLimitsTests.cpp)
branch_truce_add_core_test(allocation-failure core/AllocationFailureTests.cpp)
branch_truce_add_core_test(word-differences core/WordDifferencesTests.cpp)
# The harness every suite shares: failure messages, deferred failures, skips and the case filter.
branch_truce_add_core_test(test-harness core/TestHarnessTests.cpp)
find_program(BASH_EXECUTABLE bash REQUIRED)
add_test(NAME tooling.icon-name-collection
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/icon-name-tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/IconNameCollectionTests.cmake")
set_tests_properties(tooling.icon-name-collection PROPERTIES TIMEOUT 30)
add_test(NAME tooling.breeze-icon-staging
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/breeze-icon-staging-tests"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/BreezeIconStagingTests.cmake")
set_tests_properties(tooling.breeze-icon-staging PROPERTIES TIMEOUT 30)
add_test(NAME lifecycle.cli-guards
    COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cli/SetupGuards.sh")
set_tests_properties(lifecycle.cli-guards PROPERTIES TIMEOUT 30)
add_test(NAME lifecycle.hook-installer
    COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cli/HookInstaller.sh")
set_tests_properties(lifecycle.hook-installer PROPERTIES TIMEOUT 30)
# Every app, ui, acceptance and Git entry runs through this wrapper. It gives them a private HOME and
# XDG directories, removes those afterwards and fails the run when it created anything under the
# recovery root of the invoking user's real data directory. No suite redirects them itself.
set(private_xdg "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/with-private-xdg.sh")
# One test executable from one source file, registered as one CTest entry with the shared defaults:
# a 60 s TIMEOUT, the LABELS "unit", and exit status 77 reported as skipped. LIBS are the libraries
# under test, DEPENDS targets it runs and ARGS the arguments after the executable. Faults go in
# through the product's seams, such as storage::FileSystem. PRIVATE_XDG runs it through
# with-private-xdg.sh. WILL_FAIL marks a case that documents a known defect, so CTest reports it
# once it starts to pass.
function(branch_truce_add_unit_test name source)
    cmake_parse_arguments(PARSE_ARGV 2 unit "PRIVATE_XDG;WILL_FAIL" "TIMEOUT" "LIBS;DEPENDS;ARGS;LABELS")
    string(REGEX REPLACE "[.-]" "_" target "branch_truce_${name}_tests")
    add_executable(${target} ${source})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${target} PRIVATE ${unit_LIBS} branch_truce_build_options)
    if(unit_DEPENDS)
        add_dependencies(${target} ${unit_DEPENDS})
    endif()
    set(command $<TARGET_FILE:${target}> ${unit_ARGS})
    if(unit_PRIVATE_XDG)
        set(command ${private_xdg} ${command})
    endif()
    if(NOT unit_TIMEOUT)
        set(unit_TIMEOUT 60)
    endif()
    if(NOT unit_LABELS)
        set(unit_LABELS unit)
    endif()
    add_test(NAME ${name} COMMAND ${command})
    set_tests_properties(${name} PROPERTIES TIMEOUT ${unit_TIMEOUT} LABELS "${unit_LABELS}" SKIP_RETURN_CODE 77)
    if(unit_WILL_FAIL)
        set_tests_properties(${name} PROPERTIES WILL_FAIL TRUE)
    endif()
endfunction()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Linux only: it checks the XDG layout the wrapper guards on Linux, with GNU stat and setsid.
    add_test(NAME lifecycle.private-xdg-isolation
        COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cli/PrivateXdgIsolation.sh")
    set_tests_properties(lifecycle.private-xdg-isolation PROPERTIES TIMEOUT 30)

    # The packaging.* tests below cover the Linux packages (deb, rpm, Arch), their container CI
    # and host provisioning, with dpkg, rpm, Docker and GNU tools, so they run on Linux only.
    # Native helper contracts run without container or package-manager mutations.
    foreach(native_check IN ITEMS NativeIntegration DebianPreflight FedoraPackaging ArchPackaging PackageAdapters)
        add_test(NAME packaging.${native_check}
            COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/${native_check}.sh")
        set_tests_properties(packaging.${native_check} PROPERTIES TIMEOUT 30)
    endforeach()

    # Real ccache relocation, invalidation and fallback on small fixtures; skipped without ccache.
    add_test(NAME packaging.compiler-cache
        COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/CompilerCache.sh")
    set_tests_properties(packaging.compiler-cache PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
    # The CI fixture checks that test stages list every runtime package dependency.
    add_test(NAME packaging.ci-test-stage-depends
        COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/CiTestStageDepends.sh")
    set_tests_properties(packaging.ci-test-stage-depends PROPERTIES TIMEOUT 30)
    # The provisioning fixture checks that the host list includes every runtime package dependency.
    add_test(NAME packaging.provisioning-depends
        COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ProvisioningDepends.sh")
    set_tests_properties(packaging.provisioning-depends PROPERTIES TIMEOUT 30)
    # Host side of the installed-artifact validation and the AT-SPI probe against stub
    # container, sway and grim commands and a fake Atspi module. It exits 77,
    # reported as skipped, when jq or python3 is missing.
    add_test(NAME packaging.installed-validation-tooling
        COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/InstalledValidationTooling.sh")
    set_tests_properties(packaging.installed-validation-tooling PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
endif()
# Native replay tooling uses only Python's standard library. Its Qt driver has a
# separate build under tools/native-replay and is never linked into the app.
# Linux only: native replay drives the app on a Wayland compositor (sway).
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME tooling.native-replay
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/NativeReplayTests.py")
    set_tests_properties(tooling.native-replay PROPERTIES TIMEOUT 30)
    if(BRANCH_TRUCE_BUILD_DESKTOP)
        # Exercise the same image CLI as native replay without building its Qt Quick driver.
        # Core-only builds have no QtGui; their Python contract/lifecycle checks stay above.
        add_executable(branch_truce_native_calibration_image
            "${PROJECT_SOURCE_DIR}/tools/native-replay/ImageCheck.cpp")
        target_link_libraries(branch_truce_native_calibration_image PRIVATE
            Qt6::Core Qt6::Gui branch_truce_build_options)
        add_test(NAME tooling.native-calibration
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/NativeCalibrationTests.py"
                --image-tool $<TARGET_FILE:branch_truce_native_calibration_image>)
        set_tests_properties(tooling.native-calibration PROPERTIES TIMEOUT 30)
    endif()
endif()
if(BRANCH_TRUCE_BUILD_DESKTOP)
    branch_truce_add_unit_test(storage.text-format storage/TextFormatTests.cpp LIBS branch_truce_storage)
    branch_truce_add_unit_test(storage.recovery-store storage/RecoveryStoreTests.cpp LIBS branch_truce_storage)
    branch_truce_add_unit_test(storage.pipe storage/PipeTests.cpp LIBS branch_truce_storage)
    branch_truce_add_unit_test(storage.file-descriptors storage/FileDescriptorsTests.cpp LIBS branch_truce_storage)
    branch_truce_add_unit_test(recovery.resources storage/RecoveryResourceTests.cpp
        LIBS branch_truce_recovery PRIVATE_XDG)
    # Faults and exchange races go in through the snapshot's FileSystem. Its read-only cases skip
    # when it runs as root, which can write anyway.
    branch_truce_add_unit_test(storage.destination-writer storage/DestinationWriterTests.cpp
        LIBS branch_truce_storage TIMEOUT 30)

    # The style the app picks when its style is present (Appearance.cpp). Craft's macOS build has no
    # org.kde.desktop, so other platforms test with Fusion.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(branch_truce_test_style org.kde.desktop)
    else()
        set(branch_truce_test_style Fusion)
    endif()
    find_package(Qt6 6.6 REQUIRED COMPONENTS Test QuickTest)
    # Linux only, as native replay above.
    if(Python3_Interpreter_FOUND AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_library(branch_truce_native_replay_driver MODULE "${CMAKE_CURRENT_SOURCE_DIR}/../tools/native-replay/Driver.cpp")
        target_link_libraries(branch_truce_native_replay_driver PRIVATE
            Qt6::Core Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Test branch_truce_build_options)
        add_test(NAME tooling.native-driver-main
            COMMAND ${private_xdg} "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/NativeDriverIntegration.py"
                --app $<TARGET_FILE:branch-truce> --driver $<TARGET_FILE:branch_truce_native_replay_driver>)
        set_tests_properties(tooling.native-driver-main PROPERTIES TIMEOUT 120 LABELS tooling)
    endif()
    # The app suites build sessions whose default recovery store, mergetool socket and Qt settings
    # live under the XDG directories, so every one runs through with-private-xdg.sh.
    branch_truce_add_unit_test(fixtures.quick-scene fixtures/QuickSceneTests.cpp
        LIBS Qt6::Quick Qt6::QuickControls2 Qt6::Test PRIVATE_XDG LABELS ui)
    set_tests_properties(fixtures.quick-scene PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;LC_ALL=C.UTF-8")
    branch_truce_add_unit_test(app.session-model app/SessionModelTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    # Its process-exit case starts this executable again as the child that exits.
    branch_truce_add_unit_test(app.session-recovery app/SessionRecoveryTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG TIMEOUT 120 LABELS app)
    branch_truce_add_unit_test(app.command-guard app/CommandGuardTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.problem-text app/ProblemTextTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.selected-file app/SelectedFileTests.cpp LIBS branch_truce_controller Qt6::Test
        PRIVATE_XDG LABELS app)
    # Joined comparison presentation and revision-bound targets.
    branch_truce_add_unit_test(app.comparison-presentation app/ComparisonPresentationTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Test PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.text-change app/TextChangeTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.navigation-targets app/NavigationTargetsTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.conflict-capture app/ConflictCaptureTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.recovery-boundary-faults app/RecoveryBoundaryFaultTests.cpp
        LIBS branch_truce_controller PRIVATE_XDG LABELS app)
    branch_truce_add_unit_test(app.recovery-record app/RecoveryRecordTests.cpp
        LIBS branch_truce_controller branch_truce_storage PRIVATE_XDG LABELS app)

    # One executable from the comparison view's feature files; ComparisonViewTests.cpp selects the groups.
    add_executable(branch_truce_comparison_tests app/ComparisonViewTests.cpp app/ComparisonLayoutTests.cpp
        app/ComparisonEditingTests.cpp app/ComparisonTextTests.cpp app/ComparisonMarkTests.cpp
        app/ComparisonFoldingTests.cpp app/ComparisonResolvedTests.cpp app/ComparisonNavigationTests.cpp
        app/ComparisonSessionTests.cpp app/ComparisonBoundaryTests.cpp)
    target_include_directories(branch_truce_comparison_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_comparison_tests PRIVATE branch_truce_controller branch_truce_uiplugin
        Qt6::Widgets Qt6::QuickControls2 Qt6::Network Qt6::Test Qt6::QuickTest branch_truce_build_options)
    # The executable takes "scenes" or "boundary"; with no argument it runs both groups.
    # "display" reruns the result viewport cases on a real display and is not a ctest entry:
    #   QT_QPA_PLATFORM=wayland tests/with-private-xdg.sh build/desktop/tests/branch_truce_comparison_tests display
    # with WAYLAND_DISPLAY naming the compositor socket by absolute path, because the wrapper
    # replaces XDG_RUNTIME_DIR. "boundary" is the two Backspace and Delete fixtures that edit 262144-byte lines and an
    # 8388608-byte buffer in the real editor. Scenes use branch_truce_test_style.
    # Each timeout must be at least twice the slowest measured run.
    add_test(NAME app.comparison-view COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_comparison_tests> scenes)
    add_test(NAME app.comparison-view-boundary
        COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_comparison_tests> boundary)
    set_tests_properties(app.comparison-view PROPERTIES TIMEOUT 450 LABELS app
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=${branch_truce_test_style}")
    set_tests_properties(app.comparison-view-boundary PROPERTIES TIMEOUT 60 LABELS app
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    branch_truce_add_unit_test(app.comparison-panes app/ComparisonPanesTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Quick PRIVATE_XDG LABELS app)
    set_tests_properties(app.comparison-panes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    branch_truce_add_unit_test(app.passage-search app/PassageSearchTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Quick Qt6::Test PRIVATE_XDG LABELS app)

    branch_truce_add_unit_test(app.text-blocks app/TextBlocksTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Quick Qt6::Test PRIVATE_XDG LABELS app)
    set_tests_properties(app.text-blocks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    branch_truce_add_unit_test(app.pane-marks app/PaneMarksTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Quick PRIVATE_XDG LABELS app)
    set_tests_properties(app.pane-marks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    branch_truce_add_unit_test(app.connector-bands app/ConnectorBandsTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Quick PRIVATE_XDG LABELS app)
    set_tests_properties(app.connector-bands PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    # Built either way: with highlighting OFF it checks the plain highlighters.
    branch_truce_add_unit_test(app.syntax-highlighting app/SyntaxHighlightingTests.cpp
        LIBS branch_truce_controller branch_truce_uiplugin Qt6::Widgets Qt6::QuickControls2 Qt6::Test
        PRIVATE_XDG LABELS app)
    set_tests_properties(app.syntax-highlighting PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    # The real Main scene under the app's style and icon themes: every icon name src/ui uses
    # resolves, the sidebar and panes paint the View background of a dark and a light KDE colour
    # scheme, and every coloured line has a gutter glyph. Each exits 77, reported as skipped,
    # when this host lacks what it checks against. app/ThemeTests.cpp says how to make each fail.
    # The icon names are collected at build time from src/ui and from the model, which names
    # each file's status icon.
    file(GLOB theme_icon_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/ui/*.qml")
    list(APPEND theme_icon_sources "${PROJECT_SOURCE_DIR}/src/app/FilePresentation.cpp")
    list(JOIN theme_icon_sources "|" theme_icon_files)
    set(theme_icon_list "${CMAKE_CURRENT_BINARY_DIR}/theme-icon-names.txt")
    add_custom_command(OUTPUT "${theme_icon_list}"
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${theme_icon_list}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DQML_FILES=${theme_icon_files}" -P "${CMAKE_CURRENT_SOURCE_DIR}/app/CollectIconNames.cmake"
        DEPENDS ${theme_icon_sources} "${CMAKE_CURRENT_SOURCE_DIR}/app/CollectIconNames.cmake"
        COMMENT "Collecting the icon names in src/ui and the session model"
        VERBATIM)
    add_custom_target(branch_truce_theme_icon_names DEPENDS "${theme_icon_list}")
    add_executable(branch_truce_theme_tests app/ThemeTests.cpp)
    target_include_directories(branch_truce_theme_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_theme_tests PRIVATE branch_truce_controller branch_truce_uiplugin
        Qt6::Widgets Qt6::QuickControls2 Qt6::Test branch_truce_build_options)
    add_dependencies(branch_truce_theme_tests branch_truce_theme_icon_names)
    add_test(NAME ui.theme-icons COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_theme_tests> icons "${theme_icon_list}")
    set(theme_tests ui.theme-icons)
    # Linux only: the roles check reads KDE colour schemes through org.kde.desktop. Craft's macOS
    # build has neither, and the app's Fusion style there takes the platform palette.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME ui.theme-roles-dark COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_theme_tests> roles BreezeDark)
        add_test(NAME ui.theme-roles-light COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_theme_tests> roles BreezeLight)
        list(APPEND theme_tests ui.theme-roles-dark ui.theme-roles-light)
    endif()
    add_test(NAME ui.theme-cues COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_theme_tests> cues)
    list(APPEND theme_tests ui.theme-cues)
    set_tests_properties(${theme_tests} PROPERTIES
        TIMEOUT 60 LABELS ui SKIP_RETURN_CODE 77
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    # Runner speed is a benchmark concern. Keep CPU limits out of routine CTest runs.
    add_custom_target(benchmark-highlighted-editor
        COMMAND ${CMAKE_COMMAND} -E env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
            ${private_xdg} $<TARGET_FILE:branch_truce_theme_tests> cost
        DEPENDS branch_truce_theme_tests USES_TERMINAL)

    # PRD observable acceptance examples, driven through the real Main scene and a real Git merge.
    # Entry point and coverage notes: tests/acceptance/README.md.
    add_executable(branch_truce_journey_acceptance_tests acceptance/JourneyAcceptanceTests.cpp
        acceptance/JourneyScene.cpp acceptance/JourneySteps.cpp acceptance/WindowChecks.cpp
        acceptance/ReviewJourneys.cpp acceptance/HandoffJourneys.cpp acceptance/WindowJourneys.cpp
        acceptance/PlatformJourneys.cpp)
    target_include_directories(branch_truce_journey_acceptance_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_journey_acceptance_tests PRIVATE branch_truce_controller branch_truce_uiplugin
        Qt6::Widgets Qt6::QuickControls2 Qt6::Test branch_truce_build_options)
    # The executable takes a group name, "review", "handoff", "window" or "platform", and runs every
    # journey without one. Each journey prints a TIME line with its wall time. Platform covers a
    # right-to-left layout, a 1.5 scale factor, accessible roles and the keyboard focus chain.
    # Review covers panes, choices, editing, search and Save. Handoff covers staged drafts,
    # startup recovery and mergetool completion. Window covers fit, navigation and the close guard.
    # Each timeout must be at least twice the slowest measured run. The private XDG wrapper keeps
    # Qt's own settings and caches out of the real home and fails the run if anything reaches the
    # real recovery root; each journey's Git, recovery root and socket directory are its own.
    foreach(journey_group review handoff window platform)
        add_test(NAME acceptance.journeys-${journey_group}
            COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_journey_acceptance_tests> ${journey_group})
        set_tests_properties(acceptance.journeys-${journey_group} PROPERTIES TIMEOUT 120 LABELS acceptance
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;LC_ALL=C.UTF-8")
    endforeach()
    # The handoff group runs two more mergetool and recovery journeys than when 120 s was set.
    set_tests_properties(acceptance.journeys-handoff PROPERTIES TIMEOUT 180)
    set_tests_properties(acceptance.journeys-window PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;LC_ALL=C.UTF-8;QT_QUICK_CONTROLS_STYLE=${branch_truce_test_style}")
    set_tests_properties(acceptance.journeys-platform PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;LC_ALL=C.UTF-8;QT_QUICK_CONTROLS_STYLE=${branch_truce_test_style};QT_SCALE_FACTOR=1.5")

    # Outside Linux, Qt's default Quick Controls style is the native one, which refuses the
    # customized controls in src/ui. The QML tests that set no style run there with the style the
    # app picks. The theme tests pick it as the app does (selectControlsStyle). The Linux
    # environments do not change.
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set_property(TEST fixtures.quick-scene app.comparison-view-boundary app.comparison-panes
            app.syntax-highlighting acceptance.journeys-review acceptance.journeys-handoff
            APPEND PROPERTY ENVIRONMENT_MODIFICATION "QT_QUICK_CONTROLS_STYLE=set:${branch_truce_test_style}")
    endif()

    # macOS timeouts for the offscreen scene suites. In the second macOS CI run, each journey that
    # finished took 2.1 to 4.4 times its Linux time, mostly in Git, so the review and handoff
    # groups ran out of time with no failed wait. Platform took 66 s there. Boundary passed its
    # 262144-byte case and was still shaping and replaying the 8388608-byte buffer at 60 s, where
    # Linux CI needs 28 s for both cases. Each timeout is at least twice the macOS run time that
    # those ratios predict. The Linux values above do not change.
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        set_tests_properties(app.comparison-view-boundary PROPERTIES TIMEOUT 240)
        set_tests_properties(acceptance.journeys-review PROPERTIES TIMEOUT 400)
        set_tests_properties(acceptance.journeys-handoff PROPERTIES TIMEOUT 700)
        set_tests_properties(acceptance.journeys-window PROPERTIES TIMEOUT 300)
        set_tests_properties(acceptance.journeys-platform PROPERTIES TIMEOUT 150)
    endif()

    # One executable from the startup route files; StartupRouteTests.cpp selects the group, and each
    # group is its own CTest entry so they can run in parallel.
    add_executable(branch_truce_startup_route_tests app/StartupRouteTests.cpp app/StartupPublicationTests.cpp
        app/StartupRecoveryTests.cpp app/StartupCaptureTests.cpp app/StartupLaunchTests.cpp)
    target_include_directories(branch_truce_startup_route_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_startup_route_tests PRIVATE branch_truce_controller branch_truce_build_options)
    add_dependencies(branch_truce_startup_route_tests branch-truce)
    foreach(startup_group publication recovery capture launch)
        add_test(NAME app.startup-routes.${startup_group} COMMAND ${private_xdg}
            $<TARGET_FILE:branch_truce_startup_route_tests> $<TARGET_FILE:branch-truce> ${startup_group})
        # The whole suite's measured budget, which each group stays within.
        set_tests_properties(app.startup-routes.${startup_group} PROPERTIES TIMEOUT 1000 LABELS app)
    endforeach()

    # Linux only: it preloads the probe with LD_PRELOAD and checks the KDE and GNOME style and
    # the XDG icon theme choices, which macOS does not make.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Preloaded into the real binary to report its style and icon theme state.
        add_library(branch_truce_appearance_probe MODULE fixtures/AppearanceProbe.cpp)
        target_link_libraries(branch_truce_appearance_probe PRIVATE Qt6::Gui Qt6::QuickControls2 branch_truce_build_options)
        add_executable(branch_truce_startup_appearance_tests app/StartupAppearanceTests.cpp)
        target_include_directories(branch_truce_startup_appearance_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(branch_truce_startup_appearance_tests PRIVATE Qt6::Core branch_truce_build_options)
        target_compile_definitions(branch_truce_startup_appearance_tests PRIVATE BRANCH_TRUCE_APP_ID="${BRANCH_TRUCE_APP_ID}")
        add_dependencies(branch_truce_startup_appearance_tests branch-truce branch_truce_appearance_probe)
        add_test(NAME app.startup-appearance COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_startup_appearance_tests>
            $<TARGET_FILE:branch-truce> $<TARGET_FILE:branch_truce_appearance_probe>)
        # A case whose host theme package is missing is reported as skipped; 77 means every case was.
        set_tests_properties(app.startup-appearance PROPERTIES TIMEOUT 90 LABELS app SKIP_RETURN_CODE 77)
    endif()

    # Mark resolved and the result commands through the application, on real repositories.
    branch_truce_add_unit_test(app.mark-resolved app/MarkResolvedTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG TIMEOUT 90 LABELS app)
    # The publisher alone, on a session store and coordinator without a window.
    branch_truce_add_unit_test(publication.resolution-publisher app/ResolutionPublisherTests.cpp
        LIBS branch_truce_controller PRIVATE_XDG LABELS app)

    # The launcher protocol alone: messages, framing, the listener against misbehaving peers, paths and restore.
    branch_truce_add_unit_test(mergetool.protocol app/MergetoolProtocolTests.cpp LIBS branch_truce_mergetool_protocol
        PRIVATE_XDG TIMEOUT 60)

    branch_truce_add_unit_test(mergetool.admission app/MergetoolAdmissionTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG TIMEOUT 30 LABELS app)

    add_executable(branch_truce_mergetool_tests app/MergetoolLauncherTests.cpp)
    target_include_directories(branch_truce_mergetool_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_mergetool_tests PRIVATE branch_truce_controller branch_truce_build_options)
    add_dependencies(branch_truce_mergetool_tests branch-truce)
    add_test(NAME app.mergetool-launcher COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_mergetool_tests> $<TARGET_FILE:branch-truce>)
    # The timeout must be at least twice the slowest measured run.
    set_tests_properties(app.mergetool-launcher PROPERTIES TIMEOUT 360)

    # The fixture Git runs `git mergetool` against the launcher and an in-process session.
    # The timeout must be at least twice the slowest measured run.
    branch_truce_add_unit_test(git.mergetool-parent git/MergetoolParentTests.cpp LIBS branch_truce_controller
        PRIVATE_XDG TIMEOUT 450 LABELS git DEPENDS branch-truce ARGS $<TARGET_FILE:branch-truce>)

    branch_truce_add_unit_test(app.revision-computation app/RevisionComputationTests.cpp
        LIBS branch_truce_controller Qt6::Test PRIVATE_XDG LABELS app)
    set_tests_properties(app.revision-computation PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software")

    branch_truce_add_unit_test(app.session-execution app/SessionExecutionTests.cpp
        LIBS branch_truce_controller PRIVATE_XDG LABELS app)

    branch_truce_add_unit_test(app.session-coordinator app/SessionCoordinatorTests.cpp
        LIBS branch_truce_controller Qt6::Test PRIVATE_XDG TIMEOUT 30 LABELS app)

    # The Git suites run real Git in fixture repositories. They run under the private HOME and XDG
    # wrapper, and fixture Git reads only the fixture's global configuration.
    # The tool `git mergetool` runs in the adapter's parent staging cases.
    add_executable(branch_truce_parent_staging_fixture git/ParentStagingFixture.cpp)
    target_include_directories(branch_truce_parent_staging_fixture PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(branch_truce_parent_staging_fixture PRIVATE branch_truce_git branch_truce_build_options)
    # The timeout must be at least twice the slowest measured run.
    branch_truce_add_unit_test(git.adapter git/GitAdapterTests.cpp LIBS branch_truce_git PRIVATE_XDG TIMEOUT 90
        DEPENDS branch_truce_parent_staging_fixture ARGS $<TARGET_FILE:branch_truce_parent_staging_fixture>)
    branch_truce_add_unit_test(git.conflict-classification git/ConflictClassifierTests.cpp LIBS branch_truce_git
        PRIVATE_XDG TIMEOUT 30)
    branch_truce_add_unit_test(git.text-conversion git/TextConversionTests.cpp LIBS branch_truce_git PRIVATE_XDG)
    branch_truce_add_unit_test(git.parsing git/GitParsingTests.cpp LIBS branch_truce_git)
    branch_truce_add_unit_test(git.user-config-isolation git/UserConfigIsolationTests.cpp LIBS branch_truce_git
        PRIVATE_XDG)
    # In the first macOS CI run, each fixture Git call took up to about 75 ms (Linux: about 2 ms).
    # These suites start 150 to 4500 Git processes, so their macOS timeouts are at least twice
    # the run time at that rate.
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        set_tests_properties(git.adapter git.conflict-classification git.text-conversion git.mergetool-parent
            PROPERTIES TIMEOUT 900)
        set_tests_properties(app.session-coordinator PROPERTIES TIMEOUT 120)
        # In the second macOS CI run, app.mark-resolved finished 9 of its 28 cases in 90 s, 12 times
        # what those cases take on Linux, and app.mergetool-launcher finished 11 of 23 cases in
        # 360 s, 8 times. Neither stopped in a wait; both ran out of time. Each timeout is at least
        # twice the full run that those ratios predict.
        set_tests_properties(app.mark-resolved PROPERTIES TIMEOUT 700)
        set_tests_properties(app.mergetool-launcher PROPERTIES TIMEOUT 1000)
    endif()

    # Linux only: the measurements read memory, threads and the host from /proc, and the
    # supervisor ties each worker's life to its own with PR_SET_PDEATHSIG.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Gate profile classifies outcomes. The evidence profile publishes timings.
        # The editor workload loads the real Main scene, so the measurement links the controller and the UI.
        add_executable(branch_truce_workload_measurements performance/WorkloadMeasurements.cpp performance/Workload.cpp
            performance/Workers.cpp performance/EditorWorker.cpp performance/Supervisor.cpp performance/Report.cpp)
        target_include_directories(branch_truce_workload_measurements PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(branch_truce_workload_measurements PRIVATE branch_truce_controller branch_truce_uiplugin
            branch_truce_core branch_truce_storage branch_truce_git Qt6::Widgets Qt6::Quick Qt6::QuickControls2
            branch_truce_build_options)
        target_compile_definitions(branch_truce_workload_measurements PRIVATE
            "BRANCH_TRUCE_MEASUREMENT_BUILD=\"${CMAKE_BUILD_TYPE}\""
            "BRANCH_TRUCE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
            "BRANCH_TRUCE_EVIDENCE_TSV=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/performance/evidence.tsv\"")
        add_test(NAME performance.workloads COMMAND ${private_xdg} $<TARGET_FILE:branch_truce_workload_measurements> --profile gate)
        # Check completion, refusal and recorded resource limits without a latency threshold.
        set_tests_properties(performance.workloads PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE LABELS performance
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

        # Linux only: it checks the Linux install tree (desktop file, RUNPATH with readelf, gio launch).
        # Rebuilds a Release copy in a fixture under ${TMPDIR:-/tmp}, installs it, launches only the
        # installed files and removes the fixture.
        add_test(NAME install.prefix COMMAND ${private_xdg} "${BASH_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/verify-install-prefix.sh"
            --mergetool-tests $<TARGET_FILE:branch_truce_mergetool_tests>)
        # Serial, so its Release build does not slow the wall-clock deadlines of other tests.
        set_tests_properties(install.prefix PROPERTIES TIMEOUT 900 RUN_SERIAL TRUE)
    endif()

    # qmllint exits nonzero on any warning (src/ui/.qmllint.ini), so the generated lint target is the check.
    add_test(NAME ui.qmllint
        COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target branch_truce_ui_qmllint)
    # This invokes the build tool and may regenerate shared QML metadata. Keep it
    # exclusive of all tests reading build outputs, including the icon-name list.
    set_tests_properties(ui.qmllint PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS ui)

    add_test(NAME desktop.startup COMMAND ${private_xdg} $<TARGET_FILE:branch-truce> --smoke-test)
    set_tests_properties(desktop.startup PROPERTIES TIMEOUT 30
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()

# Recovery continuation and aggregate discovery exercise their own domain/storage boundary.
if(BRANCH_TRUCE_BUILD_DESKTOP)
    branch_truce_add_unit_test(recovery.continuation recovery/RecoveryContinuationTests.cpp
        LIBS branch_truce_session branch_truce_recovery PRIVATE_XDG)
endif()

# Stable destination reads and complete engine checkpoints have independent boundary cases.
if(BRANCH_TRUCE_BUILD_DESKTOP)
    branch_truce_add_unit_test(storage.destination-reader storage/DestinationReaderTests.cpp
        LIBS branch_truce_storage PRIVATE_XDG)
    branch_truce_add_unit_test(recovery.session-checkpoint recovery/SessionCheckpointTests.cpp
        LIBS branch_truce_recovery PRIVATE_XDG)
    branch_truce_add_unit_test(publication.large-file app/LargeFilePublicationTests.cpp
        LIBS branch_truce_controller PRIVATE_XDG TIMEOUT 60)
endif()
