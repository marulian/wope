# TODO(Phase 2): Integrate a unit test framework such as Catch2 or doctest.

add_executable(wope_smoke_test
    smoke_test.cpp
)

target_link_libraries(wope_smoke_test
    PRIVATE
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_smoke_test POST_BUILD
        COMMAND $<$<BOOL:$<TARGET_RUNTIME_DLLS:wope_smoke_test>>:${CMAKE_COMMAND}>
        ARGS
            -E copy_if_different
            $<TARGET_RUNTIME_DLLS:wope_smoke_test>
            $<TARGET_FILE_DIR:wope_smoke_test>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_smoke_test if present"
    )
endif()

add_test(NAME wope_smoke_test COMMAND wope_smoke_test)
