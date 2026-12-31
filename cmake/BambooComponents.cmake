# Copyright 2026 BamboUI Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0

# Discovers components by their folder contract. The core never names one.
#
#   components/<id>/
#     data/component.json     manifest: id, name, version, entry, props
#     api/  syntax/  logic/  ui/     at least one .cpp lives in these layers
#
# Every folder found generates one entry of build/generated/component_table.cpp:
# the manifest JSON is embedded verbatim and paired with the component's C entry
# point, so adding a component needs no edit to the core or to this file.
function(_bamboo_choose_raw_delimiter out prefix text)
    string(REGEX REPLACE "[^A-Za-z0-9_]" "" base "${prefix}")
    if(base STREQUAL "")
        set(base "BAMBOO")
    endif()
    string(LENGTH "${base}" base_length)
    if(base_length GREATER 16)
        string(SUBSTRING "${base}" 0 16 base)
    endif()
    set(index 0)
    while(TRUE)
        set(candidate "${base}")
        if(index GREATER 0)
            set(suffix "${index}")
            string(LENGTH "${suffix}" suffix_length)
            math(EXPR prefix_length "16 - ${suffix_length}")
            if(prefix_length GREATER 0)
                string(SUBSTRING "${base}" 0 ${prefix_length} candidate_base)
                set(candidate "${candidate_base}${suffix}")
            else()
                string(SHA256 "${text};${index}" digest)
                string(SUBSTRING "${digest}" 0 16 candidate)
            endif()
        endif()
        string(CONCAT terminator ")" "${candidate}" "\"")
        string(FIND "${text}" "${terminator}" collision)
        if(collision EQUAL -1)
            set(${out} "${candidate}" PARENT_SCOPE)
            return()
        endif()
        math(EXPR index "${index} + 1")
    endwhile()
endfunction()

function(bamboo_scan_components out_sources out_table)
    file(GLOB manifests CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/components/*/data/component.json")

    set(component_sources "")
    set(declarations "")
    set(installs "")

    foreach(manifest IN LISTS manifests)
        # Editing a manifest must regenerate the embedded table, not only
        # adding or removing folders.
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
        get_filename_component(data_dir "${manifest}" DIRECTORY)
        get_filename_component(component_dir "${data_dir}" DIRECTORY)
        get_filename_component(folder "${component_dir}" NAME)

        foreach(layer data api syntax logic ui)
            if(NOT IS_DIRECTORY "${component_dir}/${layer}")
                message(FATAL_ERROR
                    "component '${folder}': missing ${layer}/ (see docs/en/components/creating-a-component.md)")
            endif()
        endforeach()

        file(READ "${manifest}" raw)

        string(JSON id ERROR_VARIABLE id_error GET "${raw}" id)
        if(id_error OR NOT id)
            message(FATAL_ERROR "component '${folder}': ${manifest} has no \"id\": ${id_error}")
        endif()
        if(NOT id MATCHES "^[a-z][a-z0-9_]*$")
            message(FATAL_ERROR "component '${folder}': id '${id}' must match [a-z][a-z0-9_]*")
        endif()
        if(NOT id STREQUAL folder)
            message(FATAL_ERROR "component '${folder}': id '${id}' must match its folder name")
        endif()

        # C++ raw-string delimiters are capped at 16 characters. Long component
        # ids (e.g. "containers") would otherwise generate invalid C++.
        _bamboo_choose_raw_delimiter(delimiter "BAMBOO" "${raw}")

        string(JSON entry ERROR_VARIABLE entry_error GET "${raw}" entry)
        if(entry_error OR NOT entry)
            set(entry "${id}")
        endif()
        if(NOT entry STREQUAL id)
            message(FATAL_ERROR
                "component '${id}': entry '${entry}' must match id (the C symbol derives from it)")
        endif()

        file(GLOB_RECURSE sources CONFIGURE_DEPENDS
            "${component_dir}/api/*.cpp"
            "${component_dir}/syntax/*.cpp"
            "${component_dir}/logic/*.cpp"
            "${component_dir}/ui/*.cpp")
        list(APPEND component_sources ${sources})

        string(APPEND declarations
            "extern \"C\" void bamboo_component_entry_${id}(::bamboo::ComponentRegistry&);\n")
        string(APPEND installs
            "    registry.install(\"${id}\", R\"${delimiter}(${raw})${delimiter}\",\n"
            "                     &bamboo_component_entry_${id});\n")
    endforeach()

    set(table "${BAMBOO_GENERATED_DIR}/component_table.cpp")
    set(content "// Generated by cmake/BambooComponents.cmake. Do not edit.\n")
    string(APPEND content "#include <bamboo/component/registry.hpp>\n\n")
    string(APPEND content "${declarations}\n")
    string(APPEND content "namespace bamboo {\n\nvoid load_components(ComponentRegistry& registry) {\n")
    string(APPEND content "${installs}")
    string(APPEND content "}\n\n} // namespace bamboo\n")
    file(WRITE "${table}" "${content}")

    set(${out_sources} "${component_sources}" PARENT_SCOPE)
    set(${out_table} "${table}" PARENT_SCOPE)
endfunction()
