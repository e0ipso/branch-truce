set_source_files_properties(DiffStyle.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

foreach(_scheme IN ITEMS light dark)
    set(_flag "${PROJECT_SOURCE_DIR}/assets/branding/svg/for-${_scheme}/branch-truce-small.svg")
    set_source_files_properties("${_flag}" PROPERTIES QT_RESOURCE_ALIAS "flag-${_scheme}.svg")
    list(APPEND _flags "${_flag}")
endforeach()

qt_add_qml_module(branch_truce_ui STATIC
    URI BranchTruce VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/BranchTruce"
    IMPORTS BranchTruce.App
    IMPORT_PATH "${PROJECT_BINARY_DIR}/src/app"
    RESOURCES ${_flags}
    QML_FILES
        CodeRows.qml
        Main.qml
        PlainLabel.qml
        PlainToolTip.qml
        Pill.qml
        PaneHeader.qml
        DiffStyle.qml
        PreviewDialog.qml
        BeforeAfterPanes.qml
        ScopedChange.qml
        ComparisonView.qml
        ReadingBar.qml
        SourcePane.qml
        ResultPane.qml
        ResultContextMenu.qml
        ConnectorHandle.qml
        LineGutter.qml
        LineBackgrounds.qml
        FoldedRows.qml
        WhitespaceMarkers.qml
        HandoffDialog.qml
        HandoffRow.qml
        WholeFileDialog.qml
        ReplacementDialog.qml
        FileList.qml
        FileRow.qml
        MainToolBar.qml
        FileToolBar.qml
        FileNotices.qml
        ChoiceLane.qml
        ChoiceMenu.qml
        SourceConflictActions.qml
        ConflictActions.qml
        ConflictActionRows.qml
        ResolvedBands.qml
        SessionFooter.qml
        NamedAction.qml
        MenuAction.qml
        MenuEntry.qml
        EditActions.qml
        SnapshotPane.qml
        DialogBody.qml
        PreviewBody.qml
        PlainInlineMessage.qml
        PlainPlaceholderMessage.qml
        CenteredPlaceholder.qml
        DiscardStagedDialog.qml
    SOURCES NamedActionMenu.h StandardKeyBindings.h OutsideAppText.h ConnectorBands.cpp ConnectorBands.h PaneMarks.cpp PaneMarks.h TextBlocks.cpp TextBlocks.h ComparisonPanes.cpp ComparisonPanes.h PassageSearch.cpp PassageSearch.h ContextMenuHost.cpp ContextMenuHost.h)
# Bytecode only: QML compiled to C++ calls Qt's private API
# (QQmlPrivate::AOTCompiledContext), which pins packages to one exact Qt
# release. docs/target-platforms.md records the measured startup cost.
set_target_properties(branch_truce_ui PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
target_link_libraries(branch_truce_ui PUBLIC branch_truce_controllerplugin)
target_link_libraries(branch_truce_ui PRIVATE branch_truce_controller Qt6::Quick Qt6::QuickControls2 KF6::Kirigami branch_truce_build_options)
