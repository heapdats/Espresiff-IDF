cmake_minimum_required(VERSION 3.16)

set(IDF_COMPONENT_MANAGER 0 CACHE BOOL "" FORCE)
set(ENV{IDF_COMPONENT_MANAGER} "0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(aht20_project)