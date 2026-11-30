APPS += hello6
build/hello6: $(call dir_src,hello6) $(BASE) $(GL) $(SCREEN) $(PROC)
LIBS_hello6    := -lGLES_CM -lgf
CLIPS_hello6   := c1_mpeg2_576.mpg c2_mpeg4_480.avi c3_h264_480.mp4 c4_h264_800.mp4 \
                  c5_h264_336.mp4 c6_h264_336_na.mp4 c7_h264_336_frag.mp4 c8_h264_336.mpg
FWTOOLS_hello6 := testapp-file testapp-cmdline mmecli ShowVideoMemory memusage hbhogs

TESTS += test_lz4
build/test_lz4: tests/test_lz4.c src/hello6/lz4mini.c src/hello6/lz4mini.h
TESTLIBS_test_lz4 := -llz4
