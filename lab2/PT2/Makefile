CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -DNDEBUG -Wall -Wextra
LDLIBS   =

OBJ_DIR  = build
BIN_DIR  = bin

TARGET   = $(BIN_DIR)/img_lossless_enc
SOURCES  = img_lossless_enc.cpp lossless.cpp image.cpp indexcoder.cpp
OBJECTS  = $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SOURCES))

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJECTS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR) $(BIN_DIR):
	mkdir -p $@

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)
