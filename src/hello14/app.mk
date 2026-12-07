APPS += hello14
build/hello14: $(call dir_src,hello14) $(CAMERA) $(BASE) $(SCREEN) $(UI)
LIBS_hello14 := -lgf

TESTS += test_hello14
build/test_hello14: tests/test_hello14.cpp src/hello14/gps.cpp src/hello14/gps.h
