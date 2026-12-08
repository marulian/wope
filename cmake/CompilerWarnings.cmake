# Interface library for project-wide compiler flags and warning levels.
add_library(wope_project_options INTERFACE)

if(WOPE_ENABLE_WARNINGS)
    if(MSVC)
        target_compile_options(wope_project_options INTERFACE
            /W4
            /permissive-
            /utf-8
        )
    else()
        target_compile_options(wope_project_options INTERFACE
            -Wall
            -Wextra
            -Wpedantic
        )
    endif()
endif()
