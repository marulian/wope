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

if(WOPE_BUILD_BATTLE_CITY)
    add_executable(wope_battle_city_test
        battle_city_test.cpp
    )

    target_link_libraries(wope_battle_city_test
        PRIVATE
            wope_battle_city_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_battle_city_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_battle_city_test>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_battle_city_test>
                $<TARGET_FILE_DIR:wope_battle_city_test>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_battle_city_test if present"
        )
    endif()

    add_test(NAME wope_battle_city_test COMMAND wope_battle_city_test)
endif()
