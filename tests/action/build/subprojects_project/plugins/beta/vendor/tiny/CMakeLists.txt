cmake_minimum_required(VERSION 3.16)
project(tiny C)
add_library(tiny src/tiny.c)
target_include_directories(tiny PUBLIC include)
