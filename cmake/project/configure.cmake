# Pure C++23 headless virtual terminal core; no OS headers required.
block(PROPAGATE lib_package_dependencies)
    if(UNIX)
        find_package(Threads REQUIRED)
        target_link_libraries(${lib_target} PRIVATE Threads::Threads)
        string(APPEND lib_package_dependencies "find_dependency(Threads)\n")
    endif()
endblock()
