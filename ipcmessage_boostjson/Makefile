# Standalone build for the Boost.JSON IpcMessage prototype.
#
#   make            build the test binary
#   make test       build and run the tests
#   make test ARGS='--log_level=message'        show the timing output
#   make test ARGS='--run_test=NestedParams'    run a single suite
#   make sanitize   build and run with AddressSanitizer + UBSan
#   make clean      remove build artefacts
#
# Links the installed libboost_json. Set BOOST_ROOT to use a different Boost installation.
# Alternatively, build Boost.JSON header-only by adding a .cpp containing
# #include <boost/json/src.hpp> and removing -lboost_json.

CXX      ?= g++
CXXSTD   := -std=c++17
WARN     := -Wall -Wextra -Wpedantic
OPT      ?= -O2 -g
CPPFLAGS += -I. $(if $(BOOST_ROOT),-I$(BOOST_ROOT)/include)
CXXFLAGS += $(CXXSTD) $(WARN) $(OPT)
comma    := ,
LDFLAGS  += $(if $(BOOST_ROOT),-L$(BOOST_ROOT)/lib -Wl$(comma)-rpath$(comma)$(BOOST_ROOT)/lib)
LDLIBS   += -lboost_json

BUILD   := build
TARGET  := $(BUILD)/test_IpcMessage
SRCS    := IpcMessage.cpp tests/test_IpcMessage.cpp tests/test_main.cpp
OBJS    := $(SRCS:%.cpp=$(BUILD)/%.o)
DEPS    := $(OBJS:.o=.d)

.PHONY: all test sanitize clean

all: $(TARGET)

test: $(TARGET)
	./$(TARGET) $(ARGS)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/%.o: %.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c -o $@ $<

$(BUILD):
	mkdir -p $@

sanitize:
	$(MAKE) BUILD=build-san OPT='-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined' \
	        LDFLAGS='$(LDFLAGS) -fsanitize=address,undefined' test

clean:
	rm -rf build build-san

-include $(DEPS)
