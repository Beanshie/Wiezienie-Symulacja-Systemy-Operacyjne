CXX = g++
CXXFLAGS = -Wall -Wextra -std=c++17 -g

SRC_DIR = src
BIN_DIR = bin

COMMON_SRC = $(SRC_DIR)/common.cpp
COMMON_HDR = $(SRC_DIR)/common.h
TARGETS = $(BIN_DIR)/dyrektor $(BIN_DIR)/kontrola $(BIN_DIR)/magazyn $(BIN_DIR)/kucharz $(BIN_DIR)/gosc $(BIN_DIR)/wiezien

all: $(TARGETS)

$(BIN_DIR)/%: $(SRC_DIR)/%.cpp $(COMMON_SRC) $(COMMON_HDR)
	$(CXX) $(CXXFLAGS) $< $(COMMON_SRC) -o $@

clean:
	rm -f $(BIN_DIR)/*

reset:
	-pkill -9 -f "bin/"
	-ipcrm -a
