APPS += hello13
build/hello13: $(call dir_src,hello13) $(BASE) $(SCREEN) $(UI) $(PROC) $(VIDEO) $(V800)
LIBS_hello13  := -lgf
CLIPS_hello13 := c13_h264_480.h264 c13_h264_800.h264 c13r_h264_480.h264 c13r_h264_800.h264 \
                 c13a_h264_480.h264

TESTS += test_hello13
build/test_hello13: tests/test_hello13.cpp src/hello13/pure.cpp src/hello13/pure.h \
    src/common/v800/v800_pure.cpp src/common/v800/v800_pure.h
