APPS += hello12
build/hello12: $(call dir_src,hello12) $(BASE) $(SCREEN) $(UI) $(PROC) $(IOM) $(SBCPARSE)
LIBS_hello12  := -lgf
CLIPS_hello12 := a1_sbc_ping.sbc a2_sbc_sweep.sbc

TESTS += test_hello12
build/test_hello12: tests/test_hello12.cpp $(SBCPARSE) src/hello12/wms.cpp src/hello12/wms.h
