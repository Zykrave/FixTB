add_executable(FixTB WIN32
    main.cpp
    app.cpp
    tray.cpp
    monitor.cpp
    settings.cpp
    injector.cpp
    volume.cpp
    notifications.cpp
)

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
