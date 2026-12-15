# odin-data JSON library evaluation

Prototypes, tests and benchmarks for replacing the vendored RapidJSON in
[odin-data](https://github.com/odin-detector/odin-data). The write-up, with results and the
recommendation, is in [json_library_evaluation.md](json_library_evaluation.md).

## Contents

| Directory | What it is |
| --- | --- |
| [ipcmessage_boostjson](ipcmessage_boostjson) | `IpcMessage` reimplemented on Boost.JSON |
| [ipcmessage_nlohmann](ipcmessage_nlohmann) | `IpcMessage` reimplemented on nlohmann/json |
| [paramtree](paramtree) | Library-neutral `ParamTree`, `IpcMessage` and `ParamContainer`, with Boost.JSON and RapidJSON backends |
| [bench](bench) | Benchmark comparing all of the above with odin-data's current RapidJSON `IpcMessage` |

Each directory has a standalone Makefile; see the comment at the top of each for all targets and
options.

## Requirements

- A C++17 compiler (tested with GCC on Linux and Apple clang on macOS)
- Boost >= 1.83, including the compiled `boost_json` library
- An odin-data checkout, for the RapidJSON baseline and the RapidJSON backend. By default it is
  expected next to this repository (`../odin-data`); otherwise pass
  `ODIN_COMMON=/path/to/odin-data/cpp/common`
- `curl`, to download the nlohmann/json header on first build

If Boost is not on the compiler's default search path (e.g. Homebrew on macOS), pass `BOOST_ROOT`
to any of the Makefiles:

```sh
make BOOST_ROOT=/opt/homebrew/opt/boost ...
```

## Quick start

```sh
# Run the prototype tests
make -C ipcmessage_boostjson test
make -C ipcmessage_nlohmann test      # also downloads nlohmann/json
make -C paramtree test-all            # both backends

# Run the benchmark (needs the nlohmann header, downloaded by the step above)
make -C bench run
make -C bench compile-stats
```

On Linux, `make run` pins the benchmarks to one CPU with `taskset` (`CPU=2` by default). On macOS
there is no `taskset`, so they run unpinned and timings will be noisier.
