##################################################
# (c) Amlal El Mahrouss.
# Builds mkfs.hefs and chk.hefs from the kernel's own OpenHeFS sources.
# Host build:    make -f hefs-tools.make
# Windows build: make -f hefs-tools.make CXX=x86_64-w64-mingw32-g++ EXE=.exe
##################################################

CXX     ?= g++
EXE     ?=
KRNL     = ../private/minkernel
OUT      = dist

FLAGS    = -std=c++20 -O2 -fno-exceptions -fno-rtti -Wall -Wextra \
           -D__NE_AMD64__ -D__NEKERNEL__ -D__NE__ -D__FREESTANDING__ \
           -D__FSKIT_INCLUDES_OPENHEFS__ -D__nekernel_max_cores=8 \
           '-D__nekernel_halkit_include_processor=<HALKit/AMD64/Processor.h>' \
           -I$(KRNL) -I../private -I../private/minloader -I..

OpenHeFS_SRC = $(KRNL)/src/FS/OpenHeFS+FileSystemParser.cpp $(KRNL)/src/FS/OpenHeFS+Disk.cpp \
           $(KRNL)/src/FS/OpenHeFS+Tree.cpp $(KRNL)/src/FS/OpenHeFS+Journal.cpp \
           $(KRNL)/src/FS/OpenHeFS+Directory.cpp $(KRNL)/src/FS/OpenHeFS+Alloc.cpp \
           $(KRNL)/src/FS/OpenHeFS+Check.cpp $(KRNL)/src/AsciiUtils.cpp $(KRNL)/src/UtfUtils.cpp \
           $(KRNL)/src/Crc32.cpp libmkfs/hefs_host.cpp

HEADERS  = $(wildcard $(KRNL)/FSKit/OpenHeFS.h $(KRNL)/src/FS/OpenHeFS+Detail.h libmkfs/hefs_*.hpp)

.PHONY: all
all: $(OUT)/mkfs.hefs$(EXE) $(OUT)/chk.hefs$(EXE)

$(OUT)/mkfs.hefs$(EXE): mkfs.hefs.cpp $(OpenHeFS_SRC) $(HEADERS)
	mkdir -p $(OUT)
	$(CXX) $(FLAGS) mkfs.hefs.cpp $(OpenHeFS_SRC) -o $@

$(OUT)/chk.hefs$(EXE): chk.hefs.cpp $(OpenHeFS_SRC) $(HEADERS)
	mkdir -p $(OUT)
	$(CXX) $(FLAGS) chk.hefs.cpp $(OpenHeFS_SRC) -o $@

.PHONY: clean
clean:
	rm -f $(OUT)/mkfs.hefs$(EXE) $(OUT)/chk.hefs$(EXE)
