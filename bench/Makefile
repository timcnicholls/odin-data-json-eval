# IpcMessage serialise/deserialise benchmark: RapidJSON (current odin-data) vs the nlohmann/json,
# Boost.JSON and ParamTree (library-neutral) prototypes. ParamTree is built twice, once per
# backend: paramtree_bj (Boost.JSON) and paramtree_rj (RapidJSON fallback). The same
# bench_IpcMessage.cpp is built against each implementation.
#
#   make                 build build/bench_{rapidjson,nlohmann,boostjson,paramtree_bj,paramtree_rj}
#   make run             run them all (pinned to CPU $(CPU) where taskset is available, i.e. Linux;
#                        unpinned elsewhere, e.g. macOS) and print a combined comparison table
#   make run CPU=5 BENCH_ARGS='--time-ms 100 --repeats 5'
#   make run OPT='-O3 -march=native'   (run `make clean` first when changing OPT)
#   make compile-stats   time the compilation of each IpcMessage.cpp and report object sizes
#   make clean
#
# The nlohmann prototype's header must already be present (run `make` in ../ipcmessage_nlohmann).
#
# The RapidJSON baseline is odin-data's own IpcMessage, built from an odin-data checkout's
# cpp/common directory. By default it is found at ../../odin-data/cpp/common (this repo checked
# out next to odin-data); otherwise set ODIN_COMMON, e.g.
#   make run ODIN_COMMON=/path/to/odin-data/cpp/common
#
# Set BOOST_ROOT to use a different Boost installation. Its headers are used by every
# implementation (all include Boost headers); its libraries by those linking Boost.JSON.

comma    := ,
BOOST_CPPFLAGS := $(if $(BOOST_ROOT),-I$(BOOST_ROOT)/include)
BOOST_LDFLAGS  := $(if $(BOOST_ROOT),-L$(BOOST_ROOT)/lib -Wl$(comma)-rpath$(comma)$(BOOST_ROOT)/lib)

CXX      ?= g++
OPT      ?= -O2 -DNDEBUG
CXXFLAGS := -std=c++17 -Wall -Wextra $(BOOST_CPPFLAGS) $(OPT)
CPU      ?= 2
# CPU pinning needs taskset (Linux); without it (e.g. macOS) the benchmarks run unpinned
PIN      := $(if $(shell command -v taskset 2>/dev/null),taskset -c $(CPU))
BENCH_ARGS ?=

ODIN_COMMON ?= ../../odin-data/cpp/common
ifeq ($(wildcard $(ODIN_COMMON)/src/IpcMessage.cpp),)
  $(error The RapidJSON baseline needs odin-data's IpcMessage, not found under ODIN_COMMON=$(ODIN_COMMON). Set ODIN_COMMON=/path/to/odin-data/cpp/common)
endif

NLOHMANN    := ../ipcmessage_nlohmann
BOOSTJSON   := ../ipcmessage_boostjson
PARAMTREE   := ../paramtree

IMPLS := rapidjson nlohmann boostjson paramtree_bj paramtree_rj

rapidjson_SRC  := $(ODIN_COMMON)/src/IpcMessage.cpp
rapidjson_INC  := -I$(ODIN_COMMON)/include
rapidjson_LIBS :=
nlohmann_SRC   := $(NLOHMANN)/IpcMessage.cpp
nlohmann_INC   := -I$(NLOHMANN) -I$(NLOHMANN)/third_party
nlohmann_LIBS  :=
boostjson_SRC  := $(BOOSTJSON)/IpcMessage.cpp
boostjson_INC  := -I$(BOOSTJSON)
boostjson_LIBS := $(BOOST_LDFLAGS) -lboost_json
# ParamTree: the shared sources plus one backend directory
PARAMTREE_SHARED  := ParamTreeCommon ParamTreeJson Timestamp ParamContainer
paramtree_bj_SRC  := $(PARAMTREE)/IpcMessage.cpp
paramtree_bj_INC  := -I$(PARAMTREE) -DPARAMTREE_BACKEND_BOOSTJSON
paramtree_bj_LIBS := $(BOOST_LDFLAGS) -lboost_json
paramtree_rj_SRC  := $(PARAMTREE)/IpcMessage.cpp
paramtree_rj_INC  := -I$(PARAMTREE) -DPARAMTREE_BACKEND_RAPIDJSON -isystem $(ODIN_COMMON)/include
paramtree_rj_LIBS :=
# Additional sources (paths relative to <impl>_EXTRA_DIR), compiled with the same flags
paramtree_bj_EXTRA_DIR := $(PARAMTREE)
paramtree_bj_EXTRA     := $(PARAMTREE_SHARED) boostjson/ParamTree boostjson/Codec
paramtree_rj_EXTRA_DIR := $(PARAMTREE)
paramtree_rj_EXTRA     := $(PARAMTREE_SHARED) rapidjson/ParamTree rapidjson/Codec

BUILD    := build
BINS     := $(IMPLS:%=$(BUILD)/bench_%)
FIXTURES := $(BUILD)/fixtures
RESULTS  := $(BUILD)/results.csv

.PHONY: all run compile-stats clean

all: $(BINS)

# Per-implementation rules
define IMPL_RULES
$(BUILD)/$(1)/IpcMessage.o: $$($(1)_SRC) | $(BUILD)/$(1)
	$$(CXX) $$($(1)_INC) $$(CXXFLAGS) -MMD -MP -c -o $$@ $$<

$(BUILD)/$(1)/bench.o: bench_IpcMessage.cpp | $(BUILD)/$(1)
	$$(CXX) $$($(1)_INC) $$(CXXFLAGS) -DBENCH_IMPL=$(1) -MMD -MP -c -o $$@ $$<

$(BUILD)/$(1)/x/%.o: $$($(1)_EXTRA_DIR)/%.cpp | $(BUILD)/$(1)
	@mkdir -p $$(dir $$@)
	$$(CXX) $$($(1)_INC) $$(CXXFLAGS) -MMD -MP -c -o $$@ $$<

$(BUILD)/bench_$(1): $(BUILD)/$(1)/IpcMessage.o $(BUILD)/$(1)/bench.o $$(patsubst %,$(BUILD)/$(1)/x/%.o,$$($(1)_EXTRA))
	$$(CXX) $$(CXXFLAGS) -o $$@ $$^ $$($(1)_LIBS)

$(BUILD)/$(1):
	mkdir -p $$@
endef
$(foreach i,$(IMPLS),$(eval $(call IMPL_RULES,$(i))))

# Canonical fixture messages, encoded once by the RapidJSON implementation so that every
# implementation is timed parsing byte-identical input
$(FIXTURES): $(BUILD)/bench_rapidjson
	mkdir -p $@
	./$< --dump $@
	touch $@

run: $(BINS) $(FIXTURES)
	@rm -f $(RESULTS)
	@for i in $(IMPLS); do \
	    echo "Running bench_$$i $(if $(PIN),on CPU $(CPU),unpinned (no taskset)) ..." >&2; \
	    $(PIN) ./$(BUILD)/bench_$$i --csv --input $(FIXTURES) $(BENCH_ARGS) >> $(RESULTS) || exit 1; \
	done
	@echo
	@echo "Median ns per operation (lower is better); ratio relative to rapidjson in brackets"
	@echo "Compiler: $$($(CXX) --version | head -1)   flags: $(OPT)"
	@echo
	@awk -F, -v impls="$(filter-out rapidjson,$(IMPLS))" ' \
	    { key = $$2 "," $$3; if (!(key in seen)) { seen[key] = 1; order[n++] = key; bytes[key] = $$4 } \
	      ns[key, $$1] = $$5 } \
	    END { \
	      m = split(impls, others, " "); \
	      printf "%-12s %-13s %7s %12s", "fixture", "op", "bytes", "rapidjson"; \
	      for (j = 1; j <= m; j++) printf " %20s", others[j]; \
	      printf "\n"; \
	      for (k = 0; k < n; k++) { key = order[k]; split(key, p, ","); base = ns[key, "rapidjson"]; \
	        printf "%-12s %-13s %7d %12.1f", p[1], p[2], bytes[key], base; \
	        for (j = 1; j <= m; j++) { v = ns[key, others[j]]; printf " %11.1f (%5.2fx)", v, v / base } \
	        printf "\n" } }' $(RESULTS)
	@echo
	@echo "Raw results: $(RESULTS)"

compile-stats:
	@mkdir -p $(BUILD)
	@printf "%-13s %12s %12s\n" impl "compile (s)" "text bytes"
	@# Portable wall-clock timer: perl rather than GNU date's %N (unsupported by BSD/macOS date)
	@now() { perl -MTime::HiRes=time -e 'printf "%.6f", time'; }; \
	for i in $(IMPLS); do \
	    case $$i in \
	      rapidjson) src="$(rapidjson_SRC)"; inc="$(rapidjson_INC)";; \
	      nlohmann)  src="$(nlohmann_SRC)";  inc="$(nlohmann_INC)";; \
	      boostjson) src="$(boostjson_SRC)"; inc="$(boostjson_INC)";; \
	      paramtree_bj) src="$(paramtree_bj_SRC)"; inc="$(paramtree_bj_INC)";; \
	      paramtree_rj) src="$(paramtree_rj_SRC)"; inc="$(paramtree_rj_INC)";; \
	    esac; \
	    tmp=$(BUILD)/compile-stats-$$i.o; \
	    start=$$(now); \
	    $(CXX) $$inc $(CXXFLAGS) -c -o $$tmp $$src || exit 1; \
	    end=$$(now); \
	    text=$$(size $$tmp | awk 'NR==2 {print $$1}'); \
	    printf "%-13s %12.2f %12d\n" $$i $$(echo "$$end - $$start" | bc) $$text; \
	    rm -f $$tmp; \
	done

clean:
	rm -rf $(BUILD)

-include $(wildcard $(BUILD)/*/*.d $(BUILD)/*/x/*.d $(BUILD)/*/x/*/*.d)
