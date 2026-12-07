CXX      ?= g++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall -Wextra

img_hist: img_hist.cpp imgs.hpp
	$(CXX) $(CXXFLAGS) -o $@ img_hist.cpp

clean:
	rm -f img_hist

.PHONY: clean
