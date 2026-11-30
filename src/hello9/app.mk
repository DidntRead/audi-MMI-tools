APPS += hello9
build/hello9: $(call dir_src,hello9) $(BASE) $(SCREEN) $(UI) $(PROC) $(VIDEO)
LIBS_hello9    := -lgf
CLIPS_hello9   := c5_h264_336.mp4 c9_h264_336_cs.mp4 c11_h264_336.h264 \
                  v1_av_aac.mp4 v2_av_mp3.mp4 v3_cs_aac.mp4 v4_cs_mp3.mp4
FWTOOLS_hello9 := testapp-cmdline

# also VIDEO's pure part (H.264 bits, CS-MP4 header, live stream + gap fill)
TESTS += test_live
build/test_live: tests/test_live.cpp \
    $(foreach f,h264 csmp4 live_stream,src/common/video/$(f).cpp src/common/video/$(f).h) \
    src/common/video/stream_source.h $(foreach f,schedule paced,src/hello9/$(f).cpp src/hello9/$(f).h)
