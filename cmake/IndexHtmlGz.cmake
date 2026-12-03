# phone-central: the dashboard page, gzip-compressed at build time.
#
# pocketdial_index_html_gz(<target> [ESP])
#   Generates index_html_gz.h for <target> (HttpServer.cpp includes it) with
#   tools/gen_index_html.py --gz-out, from web/ and <target>'s own
#   COMPILE_DEFINITIONS, so the page carries exactly the guarded parts that
#   index_html.h would give that target. Each target gets its own copy in its
#   own directory, placed first on its include path. The header #errors if
#   the defines it was made for disagree with the ones it is compiled with.
#   ESP marks a device (ESP_PLATFORM) build.
function(pocketdial_index_html_gz target)
    cmake_parse_arguments(PD_GZ "ESP" "" "" ${ARGN})
    get_filename_component(repo "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    if(DEFINED PYTHON)
        set(py "${PYTHON}")                    # ESP-IDF's interpreter
    else()
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        set(py "${Python3_EXECUTABLE}")
    endif()
    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/pd_index_gz_${target}")
    set(out "${out_dir}/index_html_gz.h")
    file(GLOB_RECURSE web_src CONFIGURE_DEPENDS "${repo}/web/*")
    set(esp_flag "")
    if(PD_GZ_ESP)
        set(esp_flag "--esp")
    endif()
    add_custom_command(
        OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${out_dir}"
        COMMAND "${py}" "${repo}/tools/gen_index_html.py" --web "${repo}/web" --gz-out "${out}" ${esp_flag}
                "--defines=$<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>"
        DEPENDS "${repo}/tools/gen_index_html.py" ${web_src}
        COMMENT "Compressing the dashboard page for ${target}"
        VERBATIM)
    add_custom_target(${target}_index_html_gz DEPENDS "${out}")
    add_dependencies(${target} ${target}_index_html_gz)
    target_include_directories(${target} BEFORE PRIVATE "${out_dir}")
endfunction()
