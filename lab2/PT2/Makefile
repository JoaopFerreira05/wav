CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -DNDEBUG -Wall -Wextra
LDLIBS   =

OBJ_DIR  = build
BIN_DIR  = bin

# O codificador e o descodificador partilham tudo menos o main
TARGETS  = $(BIN_DIR)/img_lossless_enc $(BIN_DIR)/img_lossless_dec
COMMON   = lossless.cpp image.cpp indexcoder.cpp
COMMON_O = $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(COMMON))

.PHONY: all clean test
.SECONDARY:

all: $(TARGETS)

$(BIN_DIR)/%: $(OBJ_DIR)/%.o $(COMMON_O) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDLIBS)

# -MMD -MP: recompila também quando muda um .hpp
$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR) $(BIN_DIR):
	mkdir -p $@

# comprime, descomprime e compara com o original, byte a byte
test: all
	./test_lossless.sh

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

-include $(wildcard $(OBJ_DIR)/*.d)
