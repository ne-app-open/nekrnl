##################################################
# (c) Amlal El Mahrouss.
# Host-side unit tests for kernel code that has no hardware dependency.
##################################################

HOST_CXX     = g++
HOST_FLAGS   = -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic \
               -D__NE_AMD64__ -D__NEKERNEL__ -D__NE__ -D__FREESTANDING__ \
               -I./ -I../ -I../minloader -I../..
HOST_OUT     = obj/host

.PHONY: all
all: xcoff pe32

.PHONY: xcoff
xcoff:
	mkdir -p $(HOST_OUT)
	$(HOST_CXX) $(HOST_FLAGS) src/XCOFFParser.test.cc src/XCOFFParser.cpp src/AsciiUtils.cpp \
		-o $(HOST_OUT)/xcoff_parser_test
	./$(HOST_OUT)/xcoff_parser_test

.PHONY: pe32
pe32:
	mkdir -p $(HOST_OUT)
	$(HOST_CXX) $(HOST_FLAGS) src/PE32Parser.test.cc src/PE32Parser.cpp src/AsciiUtils.cpp \
		-o $(HOST_OUT)/pe32_parser_test
	./$(HOST_OUT)/pe32_parser_test

.PHONY: clean
clean:
	rm -rf $(HOST_OUT)
