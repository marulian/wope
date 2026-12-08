add_executable(wope_sandbox
    src/main.cpp
    src/gb_art.cpp
    src/game_systems.cpp
)

target_link_libraries(wope_sandbox
    PRIVATE
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_sandbox POST_BUILD
        COMMAND $<$<BOOL:$<TARGET_RUNTIME_DLLS:wope_sandbox>>:${CMAKE_COMMAND}>
        ARGS
            -E copy_if_different
            $<TARGET_RUNTIME_DLLS:wope_sandbox>
            $<TARGET_FILE_DIR:wope_sandbox>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_sandbox if present"
    )
endif()
