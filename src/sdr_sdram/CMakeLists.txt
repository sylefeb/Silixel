cmake_minimum_required(VERSION 3.5)
project(sdr_sdram)

# GPLv3 SDRAM model, see README.md
ADD_LIBRARY(sdr_sdram
  sdr_sdram.cpp
  sdr_sdram.h
  verilated.h
)

TARGET_INCLUDE_DIRECTORIES(sdr_sdram PUBLIC ${PROJECT_SOURCE_DIR}/)

# see verilated.h
TARGET_COMPILE_DEFINITIONS(sdr_sdram PRIVATE SILIXEL_SDRAM_LOG_STDERR)

# the model ignores the result of fread
IF(NOT MSVC)
TARGET_COMPILE_OPTIONS(sdr_sdram PRIVATE -Wno-unused-result)
ENDIF()
