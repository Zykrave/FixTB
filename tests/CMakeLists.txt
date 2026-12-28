add_executable(crash_stub WIN32 crash_stub.cpp)

add_executable(updater_test
    updater_test.cpp
    ${CMAKE_SOURCE_DIR}/src/app/updater.cpp
    ${CMAKE_SOURCE_DIR}/src/app/settings.cpp
)

target_include_directories(updater_test PRIVATE
    ${CMAKE_SOURCE_DIR}/shared
    ${CMAKE_SOURCE_DIR}/src/app
)

target_link_libraries(updater_test PRIVATE
    winhttp
    bcrypt
    advapi32
    shell32
    ole32
    user32
)

add_dependencies(updater_test crash_stub)
