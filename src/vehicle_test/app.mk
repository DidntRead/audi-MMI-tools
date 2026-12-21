APPS += vehicle_test
build/vehicle_test: $(call dir_src,vehicle_test) $(VEHICLE) $(CAMERA) $(CARGPS) $(CPUMON) $(BASE) $(SCREEN) $(UI)
LIBS_vehicle_test := -lgf
