APPS += hello2
build/hello2: $(call dir_src,hello2) $(BASE) $(GL)
LIBS_hello2 := -lGLES_CM -lgf
