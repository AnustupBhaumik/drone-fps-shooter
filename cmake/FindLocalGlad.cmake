# GLAD's generated C source and matching include tree must stay together.
# Accept GLAD2, legacy GLAD1, nested archive layouts, and cached custom paths.
set(GLAD2_DIR "" CACHE PATH "Optional directory containing generated GLAD files")

function(_find_glad_at root)
  if(NOT IS_DIRECTORY "${root}")
    return()
  endif()
  foreach(source IN ITEMS "${root}/src/gl.c" "${root}/gl.c")
    if(EXISTS "${source}" AND EXISTS "${root}/include/glad/gl.h")
      set(LOCAL_GLAD_SOURCE "${source}" PARENT_SCOPE)
      set(LOCAL_GLAD_INCLUDE "${root}/include" PARENT_SCOPE)
      set(LOCAL_GLAD_VERSION 2 PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(source IN ITEMS "${root}/src/glad.c" "${root}/glad.c")
    if(EXISTS "${source}" AND EXISTS "${root}/include/glad/glad.h")
      set(LOCAL_GLAD_SOURCE "${source}" PARENT_SCOPE)
      set(LOCAL_GLAD_INCLUDE "${root}/include" PARENT_SCOPE)
      set(LOCAL_GLAD_VERSION 1 PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

set(_glad_roots)
if(GLAD2_DIR)
  get_filename_component(_custom "${GLAD2_DIR}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  list(APPEND _glad_roots "${_custom}")
  # Also accept a path pointing directly to the include/ or src/ directory.
  get_filename_component(_leaf "${_custom}" NAME)
  if(_leaf STREQUAL "src" OR _leaf STREQUAL "include")
    get_filename_component(_parent "${_custom}" DIRECTORY)
    list(APPEND _glad_roots "${_parent}")
  endif()
endif()
list(APPEND _glad_roots
  "${CMAKE_CURRENT_SOURCE_DIR}/glad2"
  "${CMAKE_CURRENT_SOURCE_DIR}/GLAD2"
  "${CMAKE_CURRENT_SOURCE_DIR}/glad"
  "${CMAKE_CURRENT_SOURCE_DIR}/vendor/glad2"
  "${CMAKE_CURRENT_SOURCE_DIR}/vendor/glad")
list(REMOVE_DUPLICATES _glad_roots)

unset(LOCAL_GLAD_SOURCE)
foreach(root IN LISTS _glad_roots)
  _find_glad_at("${root}")
  if(LOCAL_GLAD_SOURCE)
    break()
  endif()
  # Downloads sometimes unpack as glad2/glad2/include or glad2/gl/include.
  if(IS_DIRECTORY "${root}")
    file(GLOB_RECURSE sources LIST_DIRECTORIES FALSE "${root}/gl.c" "${root}/glad.c")
    foreach(source IN LISTS sources)
      get_filename_component(parent "${source}" DIRECTORY)
      _find_glad_at("${parent}")
      if(NOT LOCAL_GLAD_SOURCE)
        get_filename_component(parent "${parent}" DIRECTORY)
        _find_glad_at("${parent}")
      endif()
      if(LOCAL_GLAD_SOURCE)
        break()
      endif()
    endforeach()
  endif()
  if(LOCAL_GLAD_SOURCE)
    break()
  endif()
endforeach()

if(NOT LOCAL_GLAD_SOURCE)
  string(REPLACE ";" "\n    " _searched "${_glad_roots}")
  message(FATAL_ERROR
    "No generated OpenGL loader files found. A directory named glad2 is not sufficient.\n"
    "Expected GLAD2: include/glad/gl.h and src/gl.c (or gl.c).\n"
    "Also accepted GLAD1: include/glad/glad.h and src/glad.c (or glad.c).\n"
    "Searched:\n    ${_searched}\n"
    "Set -DGLAD2_DIR=/absolute/path/to/generated/glad; use -UGLAD2_DIR to clear a stale cached path.\n"
    "If the folder contains only GLAD generator scripts, generate/download its OpenGL 3.3+ Core C files first.")
endif()
message(STATUS "Using GLAD${LOCAL_GLAD_VERSION}: ${LOCAL_GLAD_SOURCE}")
message(STATUS "GLAD include directory: ${LOCAL_GLAD_INCLUDE}")
