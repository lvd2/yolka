# AY-3-8910/8912 emulator for the classic ESP32 (built-in DAC), ESP-IDF v5.x
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Only the components this firmware uses (keeps the build small and quick).
set(COMPONENTS main)
project(ay_emul)
