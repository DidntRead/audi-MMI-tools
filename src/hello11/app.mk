APPS += hello11
build/hello11: $(call dir_src,hello11) $(CAMERA) $(BASE) $(SCREEN) $(UI)
LIBS_hello11 := -lgf

TESTS += test_hello11
build/test_hello11: tests/test_hello11.cpp src/common/camera/ipc4.cpp src/common/camera/ipc4.h \
    $(foreach f,sources watch,src/hello11/$(f).cpp src/hello11/$(f).h)
