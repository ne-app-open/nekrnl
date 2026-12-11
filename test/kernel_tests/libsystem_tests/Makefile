##################################################
# (c) Amlal El Mahrouss and NeKernel Authors, licensed under the Apache 2.0 license.
# This file is for libSystem testing.
##################################################

ROOT=../../..

GCC=x86_64-w64-mingw32-g++ -Wl,-subsystem=17
LIB=-L$(ROOT)/private/libSystem -lSystem
STD=-std=c++20 -DKT_TESTING_ENABLED
INCLUDE=-I$(ROOT)/private/libSystem -I$(ROOT)/private/libDDK -I$(ROOT)/private/libPThread \
	-I$(ROOT)/private/libPOSIX -I$(ROOT)/private -I$(ROOT)/public/frameworks -I$(ROOT)

OBJ_FILES = \
	thread.test.exe \
	memory.test.exe \
	io.test.exe \
	sem.test.exe \
	user.test.exe \
	dylib.test.exe \
	str.test.exe \
	fs.test.exe \
	sched.test.exe \
	drive.test.exe

.PHONY: all
all: $(OBJ_FILES)

%.exe: %.cc
	@echo "==> Building test: $@"
	$(GCC) $< \
		$(STD) $(INCLUDE) $(LIB) -o $(basename $<).exe

.PHONY: clean
clean:
	rm -f $(OBJ_FILES)
