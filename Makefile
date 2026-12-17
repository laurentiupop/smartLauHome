CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic -Iinclude -pthread
LDFLAGS = -pthread

OBJS = build/json.o build/house.o build/office.o

.PHONY: all test run clean

all: build/smarthome

build/%.o: src/%.cpp include/house.hpp include/json.hpp include/office.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/smarthome: src/main.cpp $(OBJS)
	$(CXX) $(CXXFLAGS) src/main.cpp $(OBJS) -o $@ $(LDFLAGS)

build/house_test: tests/house_test.cpp build/json.o build/house.o
	$(CXX) $(CXXFLAGS) tests/house_test.cpp build/json.o build/house.o -o $@ $(LDFLAGS)

test: build/house_test
	./build/house_test

run: build/smarthome
	./build/smarthome

clean:
	rm -rf build
