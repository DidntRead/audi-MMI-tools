APPS += aa_hmi
build/aa_hmi: src/aa_hmi_launch/main.cpp src/aa_hmi_launch/encstream.h src/hello5/pidscan.c src/hello5/pidscan.h \
    src/common/lmgr.c src/common/lmstate.c src/common/log.c
CXXFLAGS_aa_hmi := -Isrc/hello5

TESTS += test_encstream
build/test_encstream: tests/test_encstream.cpp src/aa_hmi_launch/encstream.h
