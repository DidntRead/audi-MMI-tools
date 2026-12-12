APPS += audi_stream_receiver
build/audi_stream_receiver: $(call dir_src,audi_stream_receiver) src/common/mono_cond.h src/common/rate_limit.h \
    $(BASE) $(SCREEN) $(CPUMON) $(VIDEO) $(CARGPS)
LIBS_audi_stream_receiver := -lusbdi -lgf

TESTS += test_proto test_config_gate
build/test_proto:       tests/test_proto.cpp $(addprefix src/audi_stream_receiver/,proto.h vasm.h ack_counts.h)
build/test_config_gate: tests/test_config_gate.cpp src/audi_stream_receiver/config_gate.h
