APPS += hello7
build/hello7: $(call dir_src,hello7) $(CAMERA) $(BASE) $(SCREEN)
LIBS_hello7 := -lgf

TESTS += test_keys test_guide test_tpad
build/test_keys:  tests/test_keys.c src/hello7/keys.c src/hello7/keys.h
build/test_tpad:  tests/test_tpad.c src/hello7/tpad.c src/hello7/tpad.h
build/test_guide: tests/test_guide.c $(foreach f,guide keys tpad,src/hello7/$(f).c src/hello7/$(f).h)
