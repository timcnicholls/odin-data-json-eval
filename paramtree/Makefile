# Standalone build for the ParamTree prototype (ParamTree + IpcMessage + ParamContainer, with no
# JSON library type in any public header), with a choice of JSON backend:
#
#   BACKEND=boostjson   Boost.JSON from the installed Boost (needs Boost >= 1.83; default)
#   BACKEND=rapidjson   the RapidJSON copy already vendored in odin-data (cpp/common/include)
#
#   make [BACKEND=...]             build the library and test binary for one backend
#   make test [BACKEND=...]        build and run the tests (ARGS='--log_level=message' for detail)
#   make test-all                  build and test both backends
#   make check-headers             verify that no public header includes a JSON library
#   make sanitize [BACKEND=...]    build and run the tests with AddressSanitizer + UBSan
#   make clean
#
# Set BOOST_ROOT to use a different Boost installation.
# BACKEND=rapidjson needs odin-data's cpp/common directory. By default it is found at
# ../../odin-data/cpp/common (this repo checked out next to odin-data); otherwise set ODIN_COMMON, e.g.
#   make test-all ODIN_COMMON=/path/to/odin-data/cpp/common

BACKEND  ?= boostjson
CXX      ?= g++
CXXSTD   := -std=c++17
WARN     := -Wall -Wextra -Wpedantic
OPT      ?= -O2 -g
comma    := ,

ODIN_COMMON ?= ../../odin-data/cpp/common

ifeq ($(BACKEND),boostjson)
  BACKEND_CPPFLAGS := -DPARAMTREE_BACKEND_BOOSTJSON
  BACKEND_LDLIBS   := -lboost_json
else ifeq ($(BACKEND),rapidjson)
  # -isystem: searched after -I. (so the prototype's own headers win) and silences RapidJSON warnings
  BACKEND_CPPFLAGS := -DPARAMTREE_BACKEND_RAPIDJSON -isystem $(ODIN_COMMON)/include
  ifeq ($(wildcard $(ODIN_COMMON)/include/rapidjson/document.h),)
    $(error BACKEND=rapidjson needs odin-data's RapidJSON headers, not found under ODIN_COMMON=$(ODIN_COMMON). Set ODIN_COMMON=/path/to/odin-data/cpp/common)
  endif
  BACKEND_LDLIBS   :=
else
  $(error Unknown BACKEND '$(BACKEND)': use boostjson or rapidjson)
endif

CPPFLAGS += -I. $(if $(BOOST_ROOT),-I$(BOOST_ROOT)/include) $(BACKEND_CPPFLAGS)
CXXFLAGS += $(CXXSTD) $(WARN) $(OPT)
LDFLAGS  += $(if $(BOOST_ROOT),-L$(BOOST_ROOT)/lib -Wl$(comma)-rpath$(comma)$(BOOST_ROOT)/lib)
LDLIBS   += $(BACKEND_LDLIBS)

BUILD_ROOT ?= build
BUILD      := $(BUILD_ROOT)/$(BACKEND)
LIB        := $(BUILD)/libparamtree.a
SHARED_SRCS  := ParamTreeCommon.cpp ParamTreeJson.cpp Timestamp.cpp IpcMessage.cpp ParamContainer.cpp
BACKEND_SRCS := $(BACKEND)/ParamTree.cpp $(BACKEND)/Codec.cpp
TEST_SRCS    := $(addprefix tests/,test_main.cpp test_ParamTree.cpp test_IpcMessage.cpp test_ParamContainer.cpp \
                test_Migration.cpp test_Timestamp.cpp test_Backend.cpp)
TARGET     := $(BUILD)/test_paramtree
LIB_OBJS   := $(addprefix $(BUILD)/,$(SHARED_SRCS:.cpp=.o) $(BACKEND_SRCS:.cpp=.o))
TEST_OBJS  := $(addprefix $(BUILD)/,$(TEST_SRCS:.cpp=.o))
DEPS       := $(LIB_OBJS:.o=.d) $(TEST_OBJS:.o=.d)

PUBLIC_HEADERS := ParamTree.h ParamTreeJson.h IpcMessage.h ParamContainer.h

.PHONY: all test test-all check-headers sanitize clean

all: $(TARGET)

test: $(TARGET)
	./$(TARGET) $(ARGS)

test-all:
	$(MAKE) BACKEND=boostjson test
	$(MAKE) BACKEND=rapidjson test

$(LIB): $(LIB_OBJS)
	ar rcs $@ $^

$(TARGET): $(TEST_OBJS) $(LIB)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(LIB) $(LDLIBS)

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c -o $@ $<

# Each public header must compile on its own and must not pull in any JSON library
check-headers:
	@status=0; for h in $(PUBLIC_HEADERS); do \
	    deps=$$(echo "#include \"$$h\"" | $(CXX) -I. $(CXXSTD) -x c++ -M - ) || { status=1; continue; }; \
	    if echo "$$deps" | grep -qE 'boost/json|nlohmann|rapidjson'; then \
	        echo "FAIL  $$h includes a JSON library:"; echo "$$deps" | tr ' ' '\n' | grep -E 'boost/json|nlohmann|rapidjson' | head -3; status=1; \
	    else echo "ok    $$h"; fi; \
	done; exit $$status

sanitize:
	$(MAKE) BUILD_ROOT=build-san OPT='-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined' \
	        LDFLAGS='$(LDFLAGS) -fsanitize=address,undefined' test

clean:
	rm -rf build build-san

-include $(DEPS)
