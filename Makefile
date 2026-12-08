# Deklaracja celow pozornych (nie sa to fizyczne pliki na dysku)
.PHONY: all clean reset

# Konfiguracja kompilatora, standardu C++17, ostrzezen oraz symboli debugowania (-g)
CXX = g++
CXXFLAGS = -Wall -Wextra -pedantic -std=c++17 -g

# Katalogi z kodem zrodlowym oraz skompilowanymi programami
SRC_DIR = src
BIN_DIR = bin

# Definicja plikow wspolnego modulu IPC oraz listy docelowych programow
COMMON_SRC = $(SRC_DIR)/common.cpp
COMMON_HDR = $(SRC_DIR)/common.h
TARGETS = $(BIN_DIR)/dyrektor $(BIN_DIR)/kontrola $(BIN_DIR)/magazyn $(BIN_DIR)/kucharz $(BIN_DIR)/gosc $(BIN_DIR)/wiezien

# Domyslny cel wywolywany po wpisaniu samej komendy 'make'
all: $(TARGETS)

# Regula wzorcowa kompilujaca kazdy program wraz ze wspolnym modulem common
$(BIN_DIR)/%: $(SRC_DIR)/%.cpp $(COMMON_SRC) $(COMMON_HDR)
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< $(COMMON_SRC) -o $@

# Usuwanie skompilowanych plikow binarnych
clean:
	rm -f $(BIN_DIR)/*

# Awaryjne zatrzymanie procesow symulacji i usuniecie osieroconych struktur IPC
reset:
	-pkill -9 -u $(USER) -f "$(CURDIR)/$(BIN_DIR)/"
	-ipcrm -a