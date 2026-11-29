CMAKE_MINIMUM_REQUIRED(VERSION 3.5)

IF(EMSCRIPTEN)
# LibSL tests for EMSCRIPTEN, which recent emcc no longer defines
ADD_DEFINITIONS(-DEMSCRIPTEN)
ENDIF()

ADD_SUBDIRECTORY(LibSL EXCLUDE_FROM_ALL)
ADD_SUBDIRECTORY(fstapi)

# Option to exclude the SDRAM device of silixel_silice
# as its model is GPLv3 (see sdr_sdram/README.md),
OPTION(SILIXEL_SDRAM "SDRAM device in silixel_silice (GPLv3)" ON)
IF(SILIXEL_SDRAM)
ADD_SUBDIRECTORY(sdr_sdram)
ENDIF()

IF(WASI OR EMSCRIPTEN)
ELSE()

SET(SHADERS
	sh_simul
	sh_posedge
	sh_outports
	sh_init
	sh_clocks
	sh_visu
)
AUTO_BIND_SHADERS( ${SHADERS} )

ADD_EXECUTABLE(silixel_demo
	silixel_demo.cc
	blif.cc
	blif.h
	sh_simul.cs
	sh_simul.h
	sh_posedge.cs
	sh_posedge.h
	sh_outports.cs
	sh_outports.h
	sh_init.cs
	sh_init.h
	sh_clocks.cs
	sh_clocks.h
	sh_visu.fp
	sh_visu.vp
	sh_visu.h
	simul_cpu.cc
	simul_cpu.h
	simul_gpu.cc
	simul_gpu.h
	read.cc
	read.h
	analyze.cc
	analyze.h
	)

IF(LINUX)
FIND_PACKAGE(GLUT REQUIRED)
TARGET_LINK_LIBRARIES(silixel_demo LibSL LibSL_gl4core ${GLUT_LIBRARIES})
ELSE()
TARGET_LINK_LIBRARIES(silixel_demo LibSL LibSL_gl4core)
ENDIF()

ENDIF()

ADD_DEFINITIONS(-DSRC_PATH=\"${CMAKE_SOURCE_DIR}\")

ADD_EXECUTABLE(silixel_trace
	silixel_trace.cc
	session.cc
	session.h
	trace_out.h
	silixel_silice.cc
	silixel_silice.h
	watch.h
	simul_cpu.cc
	simul_cpu.h
	blif.cc
	blif.h
	read.cc
	read.h
	analyze.cc
	analyze.h
	)

TARGET_LINK_LIBRARIES(silixel_trace LibSL fstapi)

IF(EMSCRIPTEN)
# runs under node.js with direct access to the host file system
# (reads the blif file, writes trace.fst in the current directory)
TARGET_LINK_OPTIONS(silixel_trace PRIVATE
  -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1)
ENDIF()

ADD_SUBDIRECTORY(silice_viewer)

# install and paths

install(TARGETS silixel_trace  RUNTIME  DESTINATION bin/)
