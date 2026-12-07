CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -DNDEBUG -Wall -Wextra -Iinclude

OBJ_DIR  = build
BIN_DIR  = bin

TARGET  = $(BIN_DIR)/img_lossy_enc
SOURCES = img_lossy_enc.cpp lossy.cpp image.cpp lossless.cpp
OBJECTS  = $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SOURCES))

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJECTS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJECTS)

$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR) $(BIN_DIR):
	mkdir -p $@

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)