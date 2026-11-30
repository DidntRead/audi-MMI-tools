APPS += hello4
build/hello4: $(call dir_src,hello4) $(BASE) $(GL)
LIBS_hello4 := -lGLES_CM -lgf -lm
