cmake_minimum_required(VERSION 3.5)
project(fstapi)

ADD_LIBRARY(fstapi
  fastlz.c
  fastlz.h
  lz4.c
  lz4.h
  fstapi.c
  fstapi.h
)

# public: fstapi.h includes zlib.h (LibSL zlib target)
TARGET_INCLUDE_DIRECTORIES(fstapi PUBLIC ${PROJECT_SOURCE_DIR}/)
TARGET_LINK_LIBRARIES(fstapi PUBLIC zlib)
