# Единый набор предупреждений для целей проекта (зависимости не трогаем).
function(argus_set_target_warnings target)
    if(MSVC) # MSVC и clang-cl
        target_compile_options(${target} PRIVATE
            /W4
            /permissive-
            /utf-8
        )
        # /Zc:preprocessor нужен только «настоящему» MSVC (clang-cl о нём лишь шумит)
        if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${target} PRIVATE /Zc:preprocessor)
        endif()
        if(ARGUS_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic
            -Wshadow
            -Wconversion
        )
        if(ARGUS_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
