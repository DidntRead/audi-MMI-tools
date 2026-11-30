APPS += hello8
build/hello8: $(filter-out src/hello8/gusa.cpp,$(call dir_src,hello8)) build/hello8-gusa.o $(BASE) $(SCREEN)
LIBS_hello8 := -lgf

# gusa.cpp alone with GCC's old sh4 atomics, so "atomics stress" compares the
# two. ",strict": without it GCC uses LL/SC for 32-bit atomics on SH-4A anyway.
build/hello8-gusa.o: src/hello8/gusa.cpp src/hello8/checks.h
	mkdir -p build
	$(RUN) shle-nto-g++ $(CXXFLAGS) -matomic-model=soft-gusa,strict -c -o $@ $<
	@$(RUN) sh4-linux-gnu-objdump -d $@ | grep -q movli.l && \
	    { echo "$@: LL/SC in the gUSA loop"; rm -f $@; exit 1; } || true

TESTS += test_hello8
build/test_hello8: tests/test_hello8.cpp $(addprefix src/hello8/,checks.cpp llcs.cpp gusa.cpp checks.h)
