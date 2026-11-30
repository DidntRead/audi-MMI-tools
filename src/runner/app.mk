APPS += runner
build/runner: $(call dir_src,runner) $(BUTTONS) $(CAMERA) $(BASE) $(SCREEN) build/gen/font_mid.h
LIBS_runner     := -lgf
CXXFLAGS_runner := -Isrc/common/buttons

TESTS += test_runner
build/test_runner: tests/test_runner.cpp $(foreach f,conf menu,src/runner/$(f).cpp src/runner/$(f).h) \
    src/common/buttons/buttons.h src/common/ipc/ch8.h
