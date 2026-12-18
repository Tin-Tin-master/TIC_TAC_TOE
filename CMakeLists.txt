cmake_minimum_required(VERSION 3.20)
project(Tic_Tac_Toe VERSION 1.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CURSES_NEED_NCURSES TRUE)
find_package(Curses REQUIRED)

add_library(network STATIC protocol.c net_io.c)
target_include_directories(network PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_library(game_logic STATIC game_logic.c)
target_link_libraries(game_logic PUBLIC network)
add_library(client_state STATIC client_state.c)
target_link_libraries(client_state PUBLIC network)

add_executable(server server.c)
target_link_libraries(server PRIVATE game_logic)

# client.c-ն պարտադիր աղբյուր է. միայն .h ֆայլերով executable չի կառուցվում։
add_executable(client client.c)
target_include_directories(client PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(client PRIVATE client_state ${CURSES_LIBRARIES})

foreach(target network game_logic client_state server client)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_core tests/test_core.c)
    target_link_libraries(test_core PRIVATE game_logic client_state)
    target_compile_options(test_core PRIVATE -Wall -Wextra -Wpedantic)
    # assert()-երը պետք են նաև Release ստուգման ժամանակ։
    target_compile_options(test_core PRIVATE -UNDEBUG)
    add_test(NAME core COMMAND test_core)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME server_integration COMMAND ${Python3_EXECUTABLE}
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_server.py --server $<TARGET_FILE:server>)
        add_test(NAME client_terminal COMMAND ${Python3_EXECUTABLE}
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_client_pty.py --client $<TARGET_FILE:client>)
    endif()
endif()
