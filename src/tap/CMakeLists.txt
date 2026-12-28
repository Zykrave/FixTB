add_library(FixTB.ExplorerTap SHARED
    dllmain.cpp
    tap_site.cpp
    visual_tree.cpp
    tap_exports.def
)

target_include_directories(FixTB.ExplorerTap PRIVATE
    ${CMAKE_SOURCE_DIR}/shared
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(FixTB.ExplorerTap PRIVATE
    windowsapp
    ole32
    user32
    shell32
)

set_target_properties(FixTB.ExplorerTap PROPERTIES
    OUTPUT_NAME "FixTB.ExplorerTap"
)
