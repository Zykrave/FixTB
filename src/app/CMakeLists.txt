option(FIXTB_EMBED_TAP_DLL "Embed FixTB.ExplorerTap.dll and icons into FixTB.exe" OFF)

set(APP_SOURCES
    main.cpp
    app.cpp
    tray.cpp
    monitor.cpp
    settings.cpp
    settings_window.cpp
    welcome_window.cpp
    injector.cpp
    volume.cpp
    blur_backdrop.cpp
    cursor_shake.cpp
    updater.cpp
)

if(FIXTB_EMBED_TAP_DLL)
    list(APPEND APP_SOURCES fixtb.rc)
endif()

add_executable(FixTB WIN32 ${APP_SOURCES})

if(FIXTB_EMBED_TAP_DLL)
    set(FIXTB_APP_ICON_PATH           "${CMAKE_BINARY_DIR}/icons/fixtb_app.ico" CACHE FILEPATH "App icon path")
    set(FIXTB_TRAY_ICON_PATH          "${CMAKE_BINARY_DIR}/icons/fixtb_tray.ico" CACHE FILEPATH "Tray icon path")
    set(FIXTB_TAP_DLL_PATH            "${CMAKE_BINARY_DIR}/src/tap/Release/FixTB.ExplorerTap.dll" CACHE FILEPATH "Tap DLL path")
    set(FIXTB_ART_BRUSH_SIDEBAR_PATH  "${CMAKE_BINARY_DIR}/icons/art_brush_sidebar.png" CACHE FILEPATH "Sidebar brush PNG")
    set(FIXTB_ART_BRUSH_TITLE_PATH    "${CMAKE_BINARY_DIR}/icons/art_brush_title.png" CACHE FILEPATH "Title brush PNG")
    set(FIXTB_ART_BRUSH_OK_PATH       "${CMAKE_BINARY_DIR}/icons/art_brush_ok.png" CACHE FILEPATH "OK brush PNG")
    set(FIXTB_ART_MOUNTAINS_LEFT_PATH "${CMAKE_BINARY_DIR}/icons/art_mountains_left.png" CACHE FILEPATH "Left mountains PNG")
    set(FIXTB_ART_MOUNTAINS_RIGHT_PATH "${CMAKE_BINARY_DIR}/icons/art_mountains_right.png" CACHE FILEPATH "Right mountains PNG")

    target_compile_definitions(FixTB PRIVATE
        FIXTB_APP_ICON_PATH=\"${FIXTB_APP_ICON_PATH}\"
        FIXTB_TRAY_ICON_PATH=\"${FIXTB_TRAY_ICON_PATH}\"
        FIXTB_TAP_DLL_PATH=\"${FIXTB_TAP_DLL_PATH}\"
        FIXTB_ART_BRUSH_SIDEBAR_PATH=\"${FIXTB_ART_BRUSH_SIDEBAR_PATH}\"
        FIXTB_ART_BRUSH_TITLE_PATH=\"${FIXTB_ART_BRUSH_TITLE_PATH}\"
        FIXTB_ART_BRUSH_OK_PATH=\"${FIXTB_ART_BRUSH_OK_PATH}\"
        FIXTB_ART_MOUNTAINS_LEFT_PATH=\"${FIXTB_ART_MOUNTAINS_LEFT_PATH}\"
        FIXTB_ART_MOUNTAINS_RIGHT_PATH=\"${FIXTB_ART_MOUNTAINS_RIGHT_PATH}\"
    )
    set_source_files_properties(fixtb.rc PROPERTIES
        OBJECT_DEPENDS "${FIXTB_APP_ICON_PATH};${FIXTB_TRAY_ICON_PATH};${FIXTB_TAP_DLL_PATH};${FIXTB_ART_BRUSH_SIDEBAR_PATH};${FIXTB_ART_BRUSH_TITLE_PATH};${FIXTB_ART_BRUSH_OK_PATH};${FIXTB_ART_MOUNTAINS_LEFT_PATH};${FIXTB_ART_MOUNTAINS_RIGHT_PATH}"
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
    gdi32
    msimg32
    advapi32
    ole32
    d2d1
    dwrite
    windowscodecs
    oleaut32
    oleacc
    winhttp
)

set_target_properties(FixTB PROPERTIES
    OUTPUT_NAME "FixTB"
    WIN32_EXECUTABLE TRUE
)
