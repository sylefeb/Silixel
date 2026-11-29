ADD_EXECUTABLE(silixel_silice
	silixel_silice_main.cc
	viewer_sim.cc
	viewer_sim.h
	viewer_dev_spimem.cc
	viewer_dev_spimem.h
	viewer_dev_flash.cc
	viewer_dev_psram.cc
	viewer_dev_uart.cc
	viewer_dev_sdcard.cc
	viewer_trace.cc
	viewer_trace.h
	viewer_silice.cc
	viewer_silice.h
	viewer_term.cc
	viewer_term.h
	viewer_ui.cc
	viewer_ui.h
	viewer_video.cc
	viewer_video.h
	viewer_style.h
	viewer_periph.cc
	viewer_periph.h
	viewer_periph_video.cc
	viewer_periph_oled.cc
	viewer_image.cc
	viewer_image.h
	viewer_spi.cc
	viewer_spi.h
	viewer_oled.cc
	viewer_oled.h
	viewer_tmds.cc
	viewer_tmds.h
	viewer_web.cc
	viewer_web.h
	viewer_web_page.inc
	../session.cc
	../session.h
	../trace_out.h
	../silixel_silice.cc
	../silixel_silice.h
	../simul_cpu.cc
	../simul_cpu.h
	../blif.cc
	../blif.h
	../read.cc
	../read.h
	../analyze.cc
	../analyze.h
	)

TARGET_LINK_LIBRARIES(silixel_silice LibSL fstapi)
IF(WIN32)
TARGET_LINK_LIBRARIES(silixel_silice ws2_32)
ENDIF()

IF(SILIXEL_SDRAM)
TARGET_SOURCES(silixel_silice PRIVATE viewer_dev_sdram.cc)
TARGET_COMPILE_DEFINITIONS(silixel_silice PRIVATE SILIXEL_SDRAM)
TARGET_LINK_LIBRARIES(silixel_silice sdr_sdram)
ENDIF()

IF(EMSCRIPTEN)
TARGET_LINK_OPTIONS(silixel_silice PRIVATE
  -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1)
ENDIF()

install(TARGETS silixel_silice  RUNTIME  DESTINATION bin/)
