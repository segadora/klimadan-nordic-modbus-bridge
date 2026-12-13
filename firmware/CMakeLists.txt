# ESP-IDF project of the bridge firmware (ESP-IDF v5.4). Build: idf.py build
cmake_minimum_required(VERSION 3.19)
# Firmware version = the release version that release-please keeps in
# .release-please-manifest.json (README.md, CI and releases). Without the file (only
# firmware/ mounted) ESP-IDF falls back to `git describe`.
set(_rp "${CMAKE_CURRENT_LIST_DIR}/../.release-please-manifest.json")
if(EXISTS "${_rp}")
    file(READ "${_rp}" _rp_json)
    string(JSON PROJECT_VER GET "${_rp_json}" ".")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(klimadan-nordic-modbus-bridge)
