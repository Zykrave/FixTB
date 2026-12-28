option(FIXTB_EMBED_TAP_DLL "Embed FixTB.ExplorerTap.dll and icons into FixTB.exe" OFF)

set(APP_SOURCES
    main.cpp
    app.cpp
    tray.cpp
    monitor.cpp
    settings.cpp
    injector.cpp
    volume.cpp
    notifications.cpp
)

if(FIXTB_EMBED_TAP_DLL)
    list(APPEND APP_SOURCES fixtb.rc)
endif()

add_executable(FixTB WIN32 ${APP_SOURCES})

if(FIXTB_EMBED_TAP_DLL)
    set(FIXTB_APP_ICON_PATH  "${CMAKE_BINARY_DIR}/icons/fixtb_app.ico" CACHE FILEPATH "App icon path")
    set(FIXTB_TRAY_ICON_PATH "${CMAKE_BINARY_DIR}/icons/fixtb_tray.ico" CACHE FILEPATH "Tray icon path")
    set(FIXTB_TAP_DLL_PATH   "${CMAKE_BINARY_DIR}/src/tap/Release/FixTB.ExplorerTap.dll" CACHE FILEPATH "Tap DLL path")

    target_compile_definitions(FixTB PRIVATE
        FIXTB_APP_ICON_PATH=\"${FIXTB_APP_ICON_PATH}\"
        FIXTB_TRAY_ICON_PATH=\"${FIXTB_TRAY_ICON_PATH}\"
        FIXTB_TAP_DLL_PATH=\"${FIXTB_TAP_DLL_PATH}\"
    )
    set_source_files_properties(fixtb.rc PROPERTIES
        OBJECT_DEPENDS "${FIXTB_APP_ICON_PATH};${FIXTB_TRAY_ICON_PATH};${FIXTB_TAP_DLL_PATH}"
    )
    add_dependencies(FixTB FixTB.ExplorerTap)
endif()

target_include_directories(FixTB PRIVATE
    ${CMAKE_SOURCE_DIR}/shared
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(FixTB PRIVATE
    user32
    shell32
    comdlg32
    dwmapi
    advapi32
    ole32
)

set_target_properties(FixTB PROPERTIES
    OUTPUT_NAME "FixTB"
    WIN32_EXECUTABLE TRUE
)
