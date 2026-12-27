# Shared compiler settings for every Vela target.

function(vela_apply_common_settings target)
    target_compile_features(${target} PRIVATE cxx_std_20)

    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4
            /permissive-
            /Zc:preprocessor
            /utf-8
            /wd4251
            /wd4275
        )
        # getenv and friends are portable C++ but deprecated by the MSVC CRT.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(VELA_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wnon-virtual-dtor
            -Wno-unused-parameter
            -Wno-missing-field-initializers
        )
        if(VELA_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

function(vela_enable_sanitizers target)
    if(MSVC)
        return()
    endif()
    if(VELA_SANITIZE)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()
