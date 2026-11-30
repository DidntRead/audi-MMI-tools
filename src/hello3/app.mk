APPS += hello3
build/hello3: $(call dir_src,hello3) $(BASE) $(GL)
LIBS_hello3 := -lGLES_CM -lgf -lm
