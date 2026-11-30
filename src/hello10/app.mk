APPS += hello10
build/hello10: $(call dir_src,hello10) $(BASE) $(SCREEN) $(UI) $(PROC) $(VIDEO)
LIBS_hello10    := -lgf
CLIPS_hello10   := c3_h264_480.mp4
FWTOOLS_hello10 := testapp-cmdline

TESTS += test_hello10_mapinfo test_hello10_iomcopy
build/test_hello10_mapinfo: tests/test_hello10_mapinfo.cpp src/hello10/mapinfo.cpp src/hello10/mapinfo.h
build/test_hello10_iomcopy: tests/test_hello10_iomcopy.cpp src/hello10/iomcopy_cfg.h
