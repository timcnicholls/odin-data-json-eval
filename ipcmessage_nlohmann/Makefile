# Standalone build for the nlohmann/json IpcMessage prototype.
#
#   make            build the test binary (downloads nlohmann/json on first use)
#   make test       build and run the tests
#   make test ARGS='--log_level=message'        show the timing output
#   make test ARGS='--run_test=NestedParams'    run a single suite
#   make sanitize   build and run with AddressSanitizer + UBSan
#   make clean      remove build artefacts
#   make distclean  also remove the downloaded nlohmann/json header
#
# Uses Boost headers only (date_time, and Boost.Test in its header-only form). Set BOOST_ROOT to
# use a different Boost installation.

CXX      ?= g++
CXXSTD   := -std=c++17
WARN     := -Wall -Wextra -Wpedantic
OPT      ?= -O2 -g
CPPFLAGS += -I. -Ithird_party $(if $(BOOST_ROOT),-I$(BOOST_ROOT)/include)
CXXFLAGS += $(CXXSTD) $(WARN) $(OPT)

NLOHMANN_VERSION := 3.12.0
NLOHMANN_SHA256  := aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63
NLOHMANN_URL     := https://github.com/nlohmann/json/releases/download/v$(NLOHMANN_VERSION)/json.hpp
NLOHMANN_HDR     := third_party/nlohmann/json.hpp

BUILD   := build
TARGET  := $(BUILD)/test_IpcMessage
SRCS    := IpcMessage.cpp tests/test_IpcMessage.cpp tests/test_main.cpp
OBJS    := $(SRCS:%.cpp=$(BUILD)/%.o)
DEPS    := $(OBJS:.o=.d)

.PHONY: all test sanitize clean distclean

all: $(TARGET)

test: $(TARGET)
	./$(TARGET) $(ARGS)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/%.o: %.cpp $(NLOHMANN_HDR) | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c -o $@ $<

$(BUILD):
	mkdir -p $@

$(NLOHMANN_HDR):
	mkdir -p $(dir $@)
	curl -fsSL -o $@.tmp $(NLOHMANN_URL)
	@# Portable checksum: GNU coreutils sha256sum (Linux), or shasum (macOS, which also has a BSD
	@# sha256sum but one that cannot read a checksum list from stdin)
	@actual=$$( { sha256sum $@.tmp 2>/dev/null || shasum -a 256 $@.tmp; } | cut -d' ' -f1 ); \
	if [ "$$actual" != "$(NLOHMANN_SHA256)" ]; then \
	    echo "SHA-256 mismatch for $(NLOHMANN_URL): got $$actual, expected $(NLOHMANN_SHA256)" >&2; \
	    rm -f $@.tmp; exit 1; \
	fi
	mv $@.tmp $@

sanitize:
	$(MAKE) BUILD=build-san OPT='-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined' \
	        LDFLAGS='-fsanitize=address,undefined' test

clean:
	rm -rf build build-san

distclean: clean
	rm -rf third_party

-include $(DEPS)
