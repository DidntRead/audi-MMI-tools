APPS += hello5
build/hello5: $(call dir_src,hello5) $(BASE) $(SCREEN) $(PROC) $(IOM) $(HBDSI)
LIBS_hello5    := -lasound -lgf
FWTOOLS_hello5 := testapp-file
FILES_hello5   := src/hello5/beep.wav

TESTS += test_pulse test_svcid test_pidscan test_ducklink
build/test_pulse:    tests/test_pulse.c src/hello5/pulse.c src/hello5/pulse.h
build/test_svcid:    tests/test_svcid.c src/hello5/svcid.c src/hello5/svcid.h
build/test_pidscan:  tests/test_pidscan.c src/hello5/pidscan.c src/hello5/pidscan.h
build/test_ducklink: tests/test_ducklink.c src/hello5/ducklink.c src/hello5/ducklink.h $(call common,log)
