# ESP-IDF project for the hermes device firmware. Build with `idf.py build` from this folder (see README.md).
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only the components that main asks for, not every component ESP-IDF ships.
idf_build_set_property(MINIMAL_BUILD ON)
project(hermes)
