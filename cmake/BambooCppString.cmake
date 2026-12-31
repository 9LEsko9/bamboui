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

# Chooses a valid C++ raw-string delimiter that does not occur in text.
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

# Emits a C++ string literal for embedded text assets.
#
# GCC/Clang accept a single raw string longer than MSVC's per-literal limit
# (shaders are 6-25 KB). On native Windows the content is split at newline
# boundaries into adjacent raw string literals (implicitly concatenated by
# C++); on every other host the original single literal is emitted unchanged.
function(bamboo_embed_cpp_string out_var content delimiter)
    _bamboo_choose_raw_delimiter(_delimiter "${delimiter}" "${content}")
    if(NOT BAMBOO_NATIVE_WINDOWS)
        set(${out_var} "R\"${_delimiter}(${content})${_delimiter}\"" PARENT_SCOPE)
        return()
    endif()

    set(_literal "")
    set(_chunk "")
    set(_pos 0)
    string(LENGTH "${content}" _len)
    while(_pos LESS _len)
        string(SUBSTRING "${content}" ${_pos} -1 _rest)
        string(FIND "${_rest}" "\n" _nl)
        if(_nl EQUAL -1)
            set(_take "${_rest}")
            string(LENGTH "${_take}" _advance)
        else()
            math(EXPR _advance "${_nl} + 1")
            string(SUBSTRING "${_rest}" 0 ${_advance} _take)
        endif()
        string(LENGTH "${_take}" _take_len)
        string(LENGTH "${_chunk}" _chunk_len)
        math(EXPR _combined_len "${_chunk_len} + ${_take_len}")
        if(_chunk_len GREATER 0 AND _combined_len GREATER 6000)
            string(APPEND _literal "\nR\"${_delimiter}(${_chunk})${_delimiter}\"")
            set(_chunk "")
        endif()
        string(APPEND _chunk "${_take}")
        math(EXPR _pos "${_pos} + ${_advance}")
    endwhile()
    if(NOT _chunk STREQUAL "")
        string(APPEND _literal "\nR\"${_delimiter}(${_chunk})${_delimiter}\"")
    endif()
    if(_literal STREQUAL "")
        set(_literal "R\"${_delimiter}()${_delimiter}\"")
    endif()
    set(${out_var} "${_literal}" PARENT_SCOPE)
endfunction()
