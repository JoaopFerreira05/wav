CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -DNDEBUG -Wall -Wextra -Iinclude
LDLIBS   =

OBJ_DIR  = build
BIN_DIR  = bin

TARGETS  = $(BIN_DIR)/img_lossy_enc $(BIN_DIR)/img_lossy_dec
COMMON   = lossy.cpp image.cpp lossless.cpp
COMMON_O = $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(COMMON))

.PHONY: all clean test experiencias
.SECONDARY:

all: $(TARGETS)

$(BIN_DIR)/%: $(OBJ_DIR)/%.o $(COMMON_O) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDLIBS)

# -MMD -MP: recompila também quando muda um .hpp
$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR) $(BIN_DIR):
	mkdir -p $@

# comprime, descomprime e mede a qualidade com o img_cmp
test: all
	./test_lossy.sh

# exercício 6
experiencias: $(BIN_DIR)/experiencias
	python3 experiencias.py

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

-include $(wildcard $(OBJ_DIR)/*.d)
