# Offline SIGFM benchmark for the GM168SEC driver.
#
#   make            # extract driver sources from the 0002 patch and build ./sigfm_bench
#   make run BG=... SESS="s1 s2 s3"
#   make clean
#
# Needs OpenCV 4 with the SIFT feature (opencv4 core/imgproc/features2d)
# and GNU make >= 4.3 (grouped targets).

CXX      ?= c++
CC       ?= cc
CXXFLAGS ?= -O2 -std=c++17 -Wall
CFLAGS   ?= -O2 -std=c11 -Wall
CV_CFLAGS := $(shell pkg-config --cflags opencv4)
CV_LIBS   := $(shell pkg-config --libs opencv4)

SRC := src
INC := -I$(SRC)

SOURCES := $(SRC)/goodix_gm168_pp.c $(SRC)/goodix_gm168_pp.h \
           $(SRC)/sigfm.cpp $(SRC)/sigfm.hpp \
           $(SRC)/sigfm_engine.cpp $(SRC)/sigfm_engine.h \
           $(SRC)/img-info.hpp $(SRC)/binary.hpp

OBJ := $(SRC)/goodix_gm168_pp.o $(SRC)/sigfm.o $(SRC)/sigfm_engine.o bench.o

.PHONY: all run clean

all: sigfm_bench

# One extraction produces every driver source (grouped target).
$(SOURCES) &: extract-sources.sh ../0002-goodixgm168sigfm-matching-driver.patch
	./extract-sources.sh

$(SRC)/goodix_gm168_pp.o: $(SRC)/goodix_gm168_pp.c $(SRC)/goodix_gm168_pp.h
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

$(SRC)/sigfm.o: $(SRC)/sigfm.cpp $(SRC)/sigfm.hpp $(SRC)/img-info.hpp $(SRC)/binary.hpp
	$(CXX) $(CXXFLAGS) $(CV_CFLAGS) $(INC) -c $< -o $@

$(SRC)/sigfm_engine.o: $(SRC)/sigfm_engine.cpp $(SRC)/sigfm_engine.h $(SRC)/sigfm.hpp
	$(CXX) $(CXXFLAGS) $(CV_CFLAGS) $(INC) -c $< -o $@

bench.o: sigfm_bench.cpp $(SRC)/goodix_gm168_pp.h $(SRC)/sigfm_engine.h
	$(CXX) $(CXXFLAGS) $(CV_CFLAGS) $(INC) -c $< -o $@

sigfm_bench: $(OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(CV_LIBS)

# Convenience: make run BG=bg.bin SESS="path/to/sess1 path/to/sess2"
BG   ?=
SESS ?=
run: sigfm_bench
	@test -n "$(BG)" || { echo "set BG=<dark-frame.bin>"; exit 1; }
	./sigfm_bench $(BG) $(SESS)

clean:
	rm -f sigfm_bench bench.o
	rm -rf $(SRC)
