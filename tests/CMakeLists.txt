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
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_smoke_test>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_smoke_test>
            $<TARGET_FILE_DIR:wope_smoke_test>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_smoke_test if present"
    )
endif()

add_test(NAME wope_smoke_test COMMAND wope_smoke_test)

if(WOPE_BUILD_F1_RACER)
    add_executable(wope_f1_racer_test
        f1_racer_test.cpp
    )

    target_link_libraries(wope_f1_racer_test
        PRIVATE
            wope_f1_racer_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_f1_racer_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_f1_racer_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_f1_racer_test>
                $<TARGET_FILE_DIR:wope_f1_racer_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_f1_racer_test if present"
        )
    endif()

    add_test(NAME wope_f1_racer_test COMMAND wope_f1_racer_test)
endif()

if(WOPE_BUILD_F1_RACER_3D)
    add_executable(wope_f1_racer_3d_test
        f1_racer_3d_test.cpp
    )

    target_link_libraries(wope_f1_racer_3d_test
        PRIVATE
            wope_f1_racer_3d_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_f1_racer_3d_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_f1_racer_3d_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_f1_racer_3d_test>
                $<TARGET_FILE_DIR:wope_f1_racer_3d_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_f1_racer_3d_test if present"
        )
    endif()

    add_test(NAME wope_f1_racer_3d_test COMMAND wope_f1_racer_3d_test)
endif()

if(WOPE_BUILD_TANK_U)
    add_executable(wope_tank_u_test
        tank_u_test.cpp
    )

    target_link_libraries(wope_tank_u_test
        PRIVATE
            wope_tank_u_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_tank_u_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_tank_u_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_tank_u_test>
                $<TARGET_FILE_DIR:wope_tank_u_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_tank_u_test if present"
        )
    endif()

    add_test(NAME wope_tank_u_test COMMAND wope_tank_u_test)
endif()

if(WOPE_BUILD_TANK_U_3D)
    add_executable(wope_tank_u_3d_test
        tank_u_3d_test.cpp
    )

    target_link_libraries(wope_tank_u_3d_test
        PRIVATE
            wope_tank_u_3d_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_tank_u_3d_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_tank_u_3d_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_tank_u_3d_test>
                $<TARGET_FILE_DIR:wope_tank_u_3d_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_tank_u_3d_test if present"
        )
    endif()

    add_test(NAME wope_tank_u_3d_test COMMAND wope_tank_u_3d_test)
endif()

if(WOPE_BUILD_CRIMSON_SURVIVOR)
    add_executable(wope_crimson_survivor_test
        crimson_survivor_test.cpp
    )

    target_link_libraries(wope_crimson_survivor_test
        PRIVATE
            wope_crimson_survivor_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_crimson_survivor_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_crimson_survivor_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_crimson_survivor_test>
                $<TARGET_FILE_DIR:wope_crimson_survivor_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_crimson_survivor_test if present"
        )
    endif()

    add_test(NAME wope_crimson_survivor_test COMMAND wope_crimson_survivor_test)
endif()

if(WOPE_BUILD_FLORIDA_PHONE_CALL)
    add_executable(wope_florida_phone_call_test
        florida_phone_call_test.cpp
    )

    target_link_libraries(wope_florida_phone_call_test
        PRIVATE
            wope_florida_phone_call_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_florida_phone_call_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_florida_phone_call_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_florida_phone_call_test>
                $<TARGET_FILE_DIR:wope_florida_phone_call_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_florida_phone_call_test if present"
        )
    endif()

    add_test(NAME wope_florida_phone_call_test COMMAND wope_florida_phone_call_test)
endif()
