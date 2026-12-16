# version 6のプリセットに必要
cmake_minimum_required(VERSION 3.25)

project(TellerProject LANGUAGES C CXX) # CはSDL3用

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/Dependencies.cmake)

# 自前のターゲット専用
add_library(teller_project_options INTERFACE)

if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(teller_project_options INTERFACE
    /utf-8
    /W4
    /permissive-
    /Zc:__cplusplus
  )
else()
  target_compile_options(teller_project_options INTERFACE
    -Wall
    -Wextra
    -Wpedantic
  )
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  # インクルードの大文字小文字の検査
  target_compile_options(teller_project_options INTERFACE
    -Wnonportable-include-path
  )
endif()

add_subdirectory(TellerLibrary)

# 動作試験用
add_subdirectory(sandbox)
