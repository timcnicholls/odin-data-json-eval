# Replacing RapidJSON in odin-data: library evaluation

This note looks at three candidates to replace the vendored RapidJSON in odin-data: Boost.JSON,
nlohmann::json and simdjson. It covers:

- what each library is like to use
- how fast the `IpcMessage` prototypes in `sandbox/` are compared with the current RapidJSON code
- what supporting Ubuntu 22.04 would involve
- a refactoring design that keeps the chosen library out of odin-data's public API, with a
  working prototype
- which library we recommend

## Background

All of odin-data's JSON use is control traffic, not detector data:

- `IpcMessage`, sent over ZeroMQ
- `ParamContainer`
- `JsonDict`
- plugin configure and status messages

The messages are small. The busiest is the per-frame `frame_ready` / `frame_release` notification
between frameReceiver and frameProcessor
([FrameReceiverRxThread.cpp:389](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameReceiver/src/FrameReceiverRxThread.cpp#L389),
[SharedBufferFrame.cpp:39](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/SharedBufferFrame.cpp#L39)). It is about
140 bytes and carries two parameters.

Reasons to move away from RapidJSON:

- **No maintenance.** The last release was in 2016. Building on Ubuntu 26 needed a local fix to
  a template body (commit `e8bf76d4`).
- **Assertions have to be patched.** `IpcMessage.h` redefines `RAPIDJSON_ASSERT` so that it throws
  an exception instead of crashing
  ([IpcMessage.h:52-58](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/common/include/IpcMessage.h#L52-L58)).
- **Awkward to use.** Every mutation needs an explicit allocator, and the API is verbose.

Raw parse speed matters less here than four other things:

- API safety
- whether the library is maintained
- whether it is packaged on the distros we support
- how much the change costs downstream code

### Cost to downstream code, whichever library we pick

The type `rapidjson::Value` appears in odin-data's public API:

- `ParamContainer`
- `IpcMessage(const rapidjson::Value&)`
- `IpcMessage::update()`
- `IpcMessage::copy_params()`
- plugin `configure` code

So every downstream detector plugin repository will need changes, whichever library we choose.
This is the largest cost of the migration. The design should make sure that downstream code
only has to change once. The first two prototypes did this with an `IpcMessage::json` alias, but
that alias still exposes the library's API. The
[refactoring design](#refactoring-design-a-library-neutral-parameter-tree) below replaces it with
a parameter tree type that hides the library completely.

## The candidates

### Boost.JSON (recommended, if the platform constraint can be met)

**Advantages**

- odin-data already depends on Boost (bimap, date_time, Boost.Test). Switching removes a
  vendored library without adding a new dependency.
- Parse and serialise speed is in the same class as RapidJSON.
- Objects keep keys in insertion order.
- Conversions with `value_to` / `value_from` are checked exactly, including numbers inside
  containers. The prototype test `ContainerElementsAreChecked` covers this.
- Errors are reported through `error_code`, and the parser gives the offset of a syntax error.
- `tag_invoke` lets us add conversions for our own types.
- Memory resources can be plugged in (for example `monotonic_resource`) if parse speed ever
  needs tuning.

**Disadvantages**

- Needs Boost 1.75 or later. The conversion API kept changing until about 1.81, and exact
  round-tripping of doubles (`number_precision::precise`) arrived in 1.83. So **1.83 is the
  practical minimum**; this is what Ubuntu 24.04 ships, and the `ParamTree` prototype has been
  tested against it.
- Its default number parsing is not exact. See
  [Number precision](#number-precision-a-problem-in-current-odin-data-too).
- Ubuntu 22.04 ships Boost 1.74. This is confirmed: odin-data's 22.04 build and CI both use it.
  RHEL 8 ships 1.66 (not checked). See
  [Vendoring Boost.JSON on Ubuntu 22.04](#vendoring-boostjson-on-ubuntu-2204) for what supporting
  22.04 would involve.
- The code is a little more verbose than with nlohmann.

### nlohmann::json (workable fallback)

**Advantages**

- The easiest API to use, which matters for people writing downstream plugins.
- A single header file. We can vendor it the same way we vendor RapidJSON today.
- Packaged on every distro we use (3.10.5 on Ubuntu 22.04), very widely used, and actively
  maintained.
- JSON Pointer, JSON Patch and `merge_patch` are built in. `merge_patch` maps naturally onto
  `update()`.

**Disadvantages**

- The slowest of the three, and it allocates the most memory. To keep keys in insertion order we
  must use `ordered_json`, which finds keys by scanning them one at a time.
- Slow to compile.
- Implicit conversions can give surprising results.
- Numeric conversions are not range-checked. The prototype has a hand-written `checked_integer`
  helper, but numbers inside containers are still unchecked (see the test
  `ContainerElementsAreNotRangeChecked`).

### simdjson (not suitable)

- It is built to parse very large documents at GB/s, and it mostly only reads JSON. Its main
  On-Demand API reads forward only and needs padded input buffers. That fits badly with
  `get_param`, which looks parameters up in any order.
- It has no editable document tree. We need one for `set_param` with paths, for
  `update()`/merge, and for round-tripping messages.
- Its support for writing JSON is recent and limited, so we would end up maintaining two JSON
  libraries.
- Its speed advantage only shows on large documents and disappears for messages of around
  100 bytes.

simdjson was therefore not prototyped or benchmarked.

## Performance comparison

### Method

The benchmark is in `sandbox/bench/`:

- **Implementations.** One source file (`bench_IpcMessage.cpp`) is compiled three times: against
  the current RapidJSON `IpcMessage` (`cpp/common`), against the nlohmann 3.12.0 prototype
  (`ordered_json`), and against the Boost.JSON 1.90 prototype.
- **API used.** Only the API common to all three: construction, `set_param` and `get_param<T>`
  with `/`-separated paths, `[]` array append, and `encode()`.
- **Messages.** Three messages, modelled on real traffic:
  - **frame_ready**: the per-frame notification, with two parameters `frame` (uint64) and
    `buffer_id` (int). 137 bytes.
  - **configure**: a frameProcessor configure command with about 30 parameters nested 2–3 levels
    deep, plus two integer arrays. 882 bytes.
  - **status**: a status reply covering 10 plugins with 20 nested parameters each, about 200
    values in total. 4197 bytes.
- **Operations timed.**
  - **build+encode**: construct the message, set every parameter, then encode it.
  - **encode**: encode a message that has already been built.
  - **parse**: construct a message from a JSON string.
  - **parse+access**: parse, then read every scalar parameter with `get_param`.
  - **round trip**: `IpcMessage(msg.encode())`.
- **Same input for every library.** The current RapidJSON implementation encodes each message
  once. All three implementations then parse those same bytes. Before any timing starts, each
  implementation checks that it parsed every value correctly.
- **Timing.** Each run is pinned to a single CPU. The iteration count is set so that one repeat
  takes about 200 ms, and the result is the median of 7 repeats. Two complete runs agreed within
  about 5%.
- **Machine and compiler.** AMD Ryzen Threadripper PRO 3975WX, g++ 15.2.0, `-O2 -DNDEBUG`,
  Ubuntu 26.04.

### Results

Median nanoseconds per operation; lower is better. The ratio in brackets compares each library
with the current RapidJSON code, so a value below 1 means faster.

| message (bytes) | operation | RapidJSON | nlohmann | Boost.JSON |
|---|---|---:|---:|---:|
| **frame_ready** (137) | build+encode | 2647 | 2605 (0.98×) | 1584 (0.60×) |
| | encode | 1395 | 2247 (1.61×) | 1215 (0.87×) |
| | parse | 1737 | 2984 (1.72×) | 1493 (0.86×) |
| | parse+access | 1867 | 3108 (1.66×) | 1626 (0.87×) |
| | round trip | 3244 | 5146 (1.59×) | 2862 (0.88×) |
| **configure** (882) | build+encode | 37083 | 21936 (0.59×) | 16678 (0.45×) |
| | encode | 3528 | 7448 (2.11×) | 4214 (1.19×) |
| | parse | 3547 | 20848 (5.88×) | 4563 (1.29×) |
| | parse+access | 129249 | 24558 (0.19×) | 8292 (0.06×) |
| | round trip | 7230 | 23138 (3.20×) | 8987 (1.24×) |
| **status** (4197) | build+encode | 152790 | 98909 (0.65×) | 83617 (0.55×) |
| | encode | 12952 | 29219 (2.26×) | 21683 (1.67×) |
| | parse | 11218 | 100691 (8.98×) | 21375 (1.91×) |
| | parse+access | 261932 | 126859 (0.48×) | 48002 (0.18×) |
| | round trip | 24544 | 97763 (3.98×) | 44453 (1.81×) |

Build cost of `IpcMessage.cpp` alone:

| | RapidJSON | nlohmann | Boost.JSON |
|---|---:|---:|---:|
| compile time (s) | 4.15 | 4.64 | 2.52 |
| object code (bytes) | 148,559 | 168,513 | 72,831 |

Boost.JSON's code size does not include its parser, which lives in the shared `libboost_json`
library.

### What the results show

1. **On the per-frame message, timestamp handling costs as much as the JSON.** We timed Boost
   date_time on its own:

   | step | time |
   |---|---:|
   | `microsec_clock::local_time()` | ~80 ns |
   | `to_iso_extended_string()` | ~660 ns |
   | `parse_delimited_time()` | ~760 ns |

   All three implementations call these functions, and they account for about half of a
   `frame_ready` encode or parse. Replacing them with a hand-written ISO-8601 formatter and
   parser would save about 1.4 µs per round trip whatever JSON library we choose. On this path
   that is a bigger saving than switching libraries. The `ParamTree` prototype now makes this
   change; see [Timestamp and copy changes](#timestamp-and-copy-changes).

2. **Raw parsing and serialising: RapidJSON is fastest, Boost.JSON is close, nlohmann is far
   behind.**
   - Boost.JSON takes 1.2–1.9× as long as RapidJSON on the larger messages.
   - nlohmann parses 6–9× slower than RapidJSON. The causes are `ordered_json`, which checks for
     duplicate keys one at a time on every insert, and a separate memory allocation for each
     value. Plain `nlohmann::json` would be faster but would not keep keys in order.

3. **The current code is slow at building and reading messages.**
   - **Building:** the current `set_param` does a lot of work on every call (existence checks,
     creating key values, linear member searches). Both prototypes build messages 1.5–2.5× faster.
   - **Reading nested paths:** `get_param("a/b/c")` copies each level of the tree into a
     temporary `IpcMessage` before descending
     ([IpcMessage.h:145-150](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/common/include/IpcMessage.h#L145-L150)). Reading every
     parameter of the status message therefore takes 262 µs, against 48 µs with Boost.JSON.
     This result also varied a lot with iteration count in short trial runs, which suggests it
     is sensitive to memory allocation. Most current plugin code reads top-level parameters,
     so in practice the effect is smaller.

4. **Part of Boost.JSON's slower serialising comes from the prototype, not the library.** Its
   `encode()` copies `params_` into a temporary document before serialising. Writing the header
   fields directly and then serialising `params_` in place should close much of the 1.2–1.7×
   gap. The `ParamTree` prototype does this, and its encoding is faster than RapidJSON for every
   message size; see [Timestamp and copy changes](#timestamp-and-copy-changes).

5. **In absolute terms all three are fast enough for the per-frame path.** Even nlohmann's
   5 µs round trip is a small fraction of one CPU core at typical frame rates. The differences
   matter more for large configure and status messages than for the per-frame path.

## Vendoring Boost.JSON on Ubuntu 22.04

Ubuntu 22.04 is in the CI matrix and ships Boost 1.74, which has no Boost.JSON. We tested whether
we could ship our own copy of Boost.JSON in the odin-data tree instead.

**Summary:** copying Boost.JSON into the tree unchanged does not work. A copy with every name
changed so that it cannot clash with system Boost does work, but it is awkward to maintain.

### Why a plain copy fails

- **No release of Boost.JSON works with Boost 1.74.** Boost.JSON first shipped in Boost 1.75.
  Current releases also need Boost.Describe (added in 1.77) and `boost::system::result` (added in
  1.78). The old standalone mode, which did not depend on Boost, no longer exists.
- **Boost.JSON brings other Boost libraries with it.** Used header-only, Boost.JSON 1.90 pulls in
  286 headers (about 2.8 MB) from 15 Boost libraries: json, mp11, system, container, config, move,
  container_hash, endian, describe, intrusive, core, assert, variant2, throw_exception and
  exception. It needs no compiled Boost libraries; from Boost.Container it uses only the
  header-only memory-resource and allocator classes.
- **Those headers clash with system Boost.** 101 of the 286 files have the same path as a header
  in Boost 1.74, and 73 of them differ. odin-data includes the 1.74 versions in the same source
  files: `IpcMessage.h` includes date_time, and the tests use Boost.Test. Only one version of
  each header can be used per source file.

### Test results

Method: we built the Boost.JSON `IpcMessage` prototype and its unit tests with the Boost 1.74
headers (official tarball, checksum verified) together with a copy of the Boost.JSON 1.90
headers. No headers came from the system's Boost 1.90 install.

| Setup | Result |
|---|---|
| Boost 1.74 on its own (baseline) | Builds and runs with g++ 15. |
| 1.74 headers searched first, Boost.JSON copy second | **Does not compile.** Over 300 errors per source file, because Boost.JSON 1.90 cannot use 1.74's core libraries. |
| Boost.JSON copy searched first, so its versions replace 1.74's core libraries | **Compiles and all tests pass, but is not safe.** `boost::system::error_code` is 16 bytes in 1.74 and 24 bytes in the copy, and `error_category` grows from 16 to 56 bytes. [FileWriterPlugin.cpp:628-631](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FileWriterPlugin.cpp#L628-L631) passes an `error_code` to the compiled 1.74 `libboost_filesystem`, and that file also includes `IpcMessage.h`. Our code and the library would disagree on the object's layout. This causes silent memory corruption, not a build error. Every compiled Boost library we link (filesystem, thread, program_options, regex) has the same exposure. |
| **Renamed copy:** namespace `boost` → `odin_boost`, macros `BOOST_` → `ODIN_BOOST_`, includes `<boost/…>` → `<odin_boost/…>` | **Works.** It compiles alongside Boost 1.74 date_time, bimap and Boost.Test in the same source files, and all the prototype's unit tests pass. The test binary contains no `boost::system` symbols, only `odin_boost::system`, so it shares nothing with system Boost. |

Limits of the test:

- We built with g++ 15. GCC 11, the Ubuntu 22.04 default, was not available. Boost 1.90 supports
  C++11 compilers much older than GCC 11, so we expect it to work, but this is untested.
- We did not link against compiled Boost 1.74 libraries. The claim that the renamed copy is
  independent rests on the symbol check.
- Only the prototype `IpcMessage` was tested.

### What a renamed copy would involve

- **Size.** The copy is about 2.8 MB in 286 files. The current RapidJSON copy is 644 KB in 35
  files. Like RapidJSON today, it would be installed with odin-data's headers and excluded from
  clang-format.
- **Updating it.** A script copies the headers and applies four regex renames. To take a new
  Boost.JSON release, rerun the script. The renames must work across line breaks: Boost.Exception
  writes `namespace` and `boost` on separate lines, and a first line-by-line attempt missed them.
- **What downstream code sees.** With the
  [`ParamTree` design](#refactoring-design-a-library-neutral-parameter-tree), nothing:
  `odin_boost` types would appear only in odin-data's own implementation files. Moving to system
  Boost.JSON later would not affect downstream code at all.
- **Building it.** Exactly one source file in the OdinData library includes
  `<odin_boost/json/src.hpp>`, which compiles the library code.
- **Licence.** The Boost Software License allows us to include the code in our tree.
- **Platforms.** Use the copy on every platform, not only on 22.04, so that there is a single
  code path.

### Options for Ubuntu 22.04, in order of preference

1. **Drop Ubuntu 22.04 when the migration lands.** Canonical's standard support for 22.04 ends
   in 2027 (exact date to be confirmed). CI already builds it in Debug only, because Release
   builds fail there.
2. **Keep RapidJSON as a `ParamTree` backend for 22.04 only.** Use system Boost.JSON (1.83 or
   later) everywhere else. Because `ParamTree` hides the library, downstream code is the same on
   both, and the vendored RapidJSON we already carry is the only extra code. The
   [backend prototype](#a-second-backend-rapidjson-for-ubuntu-2204) shows that this works and
   that the two backends behave the same, apart from the text of doubles. It is also no slower
   than the current code. This is the best option if 22.04 must stay supported.
3. **Require Boost 1.83 or later, and build Boost from source on 22.04**, in CI and as documented
   for users. Nothing needs renaming, but downstream plugins on 22.04 must be built against the
   same Boost.
4. **Ship the renamed copy.** The test above shows it works, at the costs listed in the previous
   section. Option 2 now does the same job with code we already have.
5. **Use nlohmann::json on all platforms**, if none of the above is acceptable.

## Refactoring design: a library-neutral parameter tree

Choosing a library is the smaller part of this migration. The larger part is deciding what
odin-data exposes in place of `rapidjson::Value`. This section answers three questions:

- Where does RapidJSON leak out of `IpcMessage` and `ParamContainer`?
- Is there an abstraction that does not assume the data is JSON?
- Could `ParamTree`, `ParamContainer` or both fill that role?

A working prototype backs up the answers.

### Where RapidJSON leaks today

There are about 35 direct uses outside `IpcMessage` and `ParamContainer`. Only one group (the
outbound JSON messages) actually needs to be JSON:

| Pattern | Sites | Examples | Library-neutral replacement |
|---|---|---|---|
| Build a sub-message from a subtree: `IpcMessage x(config.get_param<const rapidjson::Value&>("file"))` | 17 | [FrameProcessorController.cpp:418-688](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FrameProcessorController.cpp#L418), [FileWriterPlugin.cpp:333-365](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FileWriterPlugin.cpp#L333), ParameterAdjustmentPlugin, [FrameReceiverController.cpp:428](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameReceiver/src/FrameReceiverController.cpp#L428) | `IpcMessage x(config.get_param<ParamTree>("file"))` |
| Read an array by looping over the raw value | 6 | [FileWriterPlugin.cpp:746-772](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FileWriterPlugin.cpp#L746) (dims, chunks), [GapFillPlugin.cpp:210-260](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/GapFillPlugin.cpp#L210) | `get_param<std::vector<T>>` |
| Copy a subtree from one message to another | 1 | [FrameReceiverController.cpp:1020](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameReceiver/src/FrameReceiverController.cpp#L1020) | `set_param("decoder", other.get_param<ParamTree>("decoder"))` |
| Read a scalar, or a subtree as text, through the raw value | 2 | [ParameterPublishPlugin.cpp:106](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/ParameterPublishPlugin.cpp#L106), [FrameProcessorController.cpp:446](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FrameProcessorController.cpp#L446) | `get_param<std::string>`, `encode_params(path)` |
| Parse JSON text that holds an array of configuration messages | 3 | FrameProcessorApp and FrameReceiverApp config files, stored configurations at [FrameProcessorController.cpp:469](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FrameProcessorController.cpp#L469) | `params_from_json(text).elements()` |
| Build JSON messages for external consumers | 5 | LiveView header, Kafka header (one per frame), meta publisher at [FrameProcessorController.cpp:200](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FrameProcessorController.cpp#L200), `JsonDict` and Acquisition | Build a `ParamTree`, then call `params_to_json` |
| Tests | 3 | Kafka, ParameterPublish and LiveView plugin tests | Tests may use the library directly |

Also:

- [LiveViewPlugin.h](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/include/LiveViewPlugin.h#L68) and
  [Acquisition.h](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/include/Acquisition.h#L110) expose `rapidjson::Document`
  in the signatures of private methods. The three Acquisition helpers are declared but never
  defined or used, so they can simply be deleted.
- No plugin base-class header exposes RapidJSON. The downstream breakage comes entirely from
  plugin code calling `get_param<const rapidjson::Value&>`, which is the pattern odin-data's own
  plugins use.

### Can ParamContainer be the abstraction?

Not as the general-purpose value type. It works as a typed layer on top of one.

- **It binds data rather than holding it.** `ParamContainer` links references to C++ member
  variables with paths, and `encode`/`update` copy values between those members and a document.
  A message has to carry trees whose shape is not known in advance. For example, the
  frameProcessor controller passes each plugin the subtree under that plugin's name.
  `ParamContainer` cannot represent such a tree.
- **Its heaviest user shows the gap.** `ParamContainer` has no users inside odin-data. In
  `odin-data-dpdk`, 17 configuration and status classes derive from it, and they still need raw
  JSON:
  - `DpdkCoreConfiguration` binds `ParamContainer::Document` members to hold free-form
    configuration for each worker core.
  - It finds subtrees with `rapidjson::Pointer` and returns `const ParamContainer::Value*`.
  - Nested sections are applied by hand, for example
    `dpdk_device_.update((*value_ptr)["dpdk_device"])`.
  - Data passes to and from `IpcMessage` through a `Document`, via `copy_params` and
    `update(Value, prefix)`.

  As a result, that repository refers to `Value` 74 times and `Document` 28 times.
- **Its public API is already tied to RapidJSON:** the `Value`/`Document` typedefs,
  `update(const Value&)` and `encode(Document&, prefix)`. It has to be ported whichever option we
  choose.
- **It has a latent bug.** It declares a copy constructor but not a copy assignment operator, so
  the compiler-generated assignment copies the bindings. Those bindings refer to the source
  object's members. After `a = b`, calling `a.update(...)` writes into `b`. We have not checked
  whether DPDK code ever assigns one container to another.

### Proposed design

The design has four parts:

1. **`ParamTree`, a library-neutral tree type.**
   - It owns values in the JSON data model: null, bool, integer, double, string, array, object.
   - The JSON library is hidden behind a private implementation pointer, so its public header
     includes only the standard library.
   - Its API:
     - `has(path)`, and `get<T>(path)` with or without a default
     - `set(path, value)`, where a trailing `[]` appends to an array
     - `subtree(path)`, `names(path)`, `elements(path)`
     - `kind(path)`, `size(path)`, `merge(other, prefix)`, `erase(path)` and equality
   - The supported types are fixed and checked at compile time: bool, all standard integer
     types, float, double, `std::string`, `ParamTree`, and `std::vector` of any of these.
     Numeric conversions are exact: reading a value that does not fit the requested type throws.
2. **Text encoding kept separate from the tree.** `params_to_json` and `params_from_json` live in
   `ParamTreeJson.h`, so `ParamTree` itself does not assume JSON text. Another encoding with the
   same data model, such as MessagePack or CBOR, could sit alongside it.
3. **`IpcMessage` becomes a message envelope around a `ParamTree`.** The envelope holds the
   message type, value, id and timestamp. The `ParamTree` API replaces each RapidJSON method:

   | RapidJSON version | Replacement |
   |---|---|
   | `get_param<const rapidjson::Value&>(path)` | `get_param<ParamTree>(path)` |
   | `IpcMessage(const Value&, type, val)` | `IpcMessage(ParamTree, type, val)` |
   | `copy_params` | `params()`, which gives direct access to the tree |
   | `update(const Value&, prefix)` | `update(const ParamTree&, prefix)` |

4. **`ParamContainer` rebuilt as a typed layer over `ParamTree`.**
   - `update(const ParamTree&)` and `encode(ParamTree&, prefix)` replace the RapidJSON versions.
   - `bind_param<T>` accepts any supported type, so `bind_vector_param` becomes a synonym.
   - `bind_param<ParamTree>` holds a free-form subtree, replacing the DPDK `Document` members.
   - The new `bind_container(child, path)` binds a nested container to a path, replacing
     hand-written updates of nested sections.
   - Bindings are never copied, which fixes the bug described above.
   - `std::function` and lambdas replace `boost::function` and `boost::bind`.

The JSON library then appears only in the backend's implementation files: in the prototype,
`ParamTreeImpl.h`, `ParamTree.cpp` and `Codec.cpp`.
The outbound JSON messages (LiveView, Kafka, meta publisher, `JsonDict`) build a `ParamTree` and
serialise it.

### Why not an `IpcMessage::json` alias

An alias such as `IpcMessage::json = boost::json::value` is less work, but plugins would then
write code against the Boost.JSON API. The next change of library would break them again, which
is exactly the cost we are paying now. With `ParamTree`, downstream code changes once and is then
unaffected by any later change of library. It also suits the Ubuntu 22.04 fallback, because a
renamed `odin_boost` copy would never appear in a public header.

### Prototype

The prototype is in `sandbox/paramtree/`. It contains `ParamTree`, its JSON codec, `IpcMessage`,
`ParamContainer`, and hand-written timestamp formatting and parsing. It was first written over
Boost.JSON alone. It was later split into shared code and two backends, Boost.JSON and RapidJSON;
see [A second backend](#a-second-backend-rapidjson-for-ubuntu-2204). The results in this section
are for the Boost.JSON backend, built against Boost 1.90 and also tested against 1.83.

**Results**

- **Tests.** All tests pass, and an AddressSanitizer + UBSan build is clean. There are six test
  suites here, plus a seventh, for backend parity, described later:
  - `ParamTree`, including conversion checks, paths, merge, erase, and copy and move behaviour.
  - JSON round-tripping, including the error offset reported for invalid input.
  - `IpcMessage`. This reuses the "Original" suite unchanged; that suite is a port of odin-data's
    `IpcMessageUnitTest.cpp`. New tests are added for the `ParamTree` API.
  - `ParamContainer`, using configuration classes modelled on DPDK's `PacketRxConfiguration` and
    `DpdkCoreConfiguration`. These cover nested containers, free-form subtrees, the bridge to
    `IpcMessage`, and copies keeping their own bindings.
  - **Migration.** Each test reproduces one pattern from the table above. The original RapidJSON
    code is quoted in a comment, followed by its `ParamTree` replacement.
  - **Timestamps.** The hand-written timestamp code is checked against Boost date_time; see
    [Timestamp and copy changes](#timestamp-and-copy-changes).
- **Header check.** `make check-headers` confirms that none of the four public headers includes
  any JSON library.
- **Speed.** The prototype is the fourth column in the benchmark below; the method is the same as
  in [Performance comparison](#performance-comparison). Times are median nanoseconds per
  operation, with the ratio against RapidJSON in brackets.

  | message | operation | RapidJSON | Boost.JSON prototype | ParamTree prototype |
  |---|---|---:|---:|---:|
  | frame_ready | build+encode | 2956 | 1622 (0.55×) | 678 (0.23×) |
  | | encode | 1394 | 1212 (0.87×) | 271 (0.19×) |
  | | parse | 1758 | 1535 (0.87×) | 648 (0.37×) |
  | | parse+access | 1859 | 1658 (0.89×) | 782 (0.42×) |
  | | round trip | 3271 | 2883 (0.88×) | 997 (0.30×) |
  | configure | encode | 3574 | 4200 (1.17×) | 1236 (0.35×) |
  | | parse | 3581 | 4598 (1.28×) | 3705 (1.03×) |
  | | parse+access | 130974 | 8348 (0.06×) | 7414 (0.06×) |
  | | round trip | 7317 | 9117 (1.25×) | 5027 (0.69×) |
  | status | encode | 12948 | 22153 (1.71×) | 6306 (0.49×) |
  | | parse | 11352 | 21816 (1.92×) | 19966 (1.76×) |
  | | parse+access | 270671 | 49060 (0.18×) | 47327 (0.17×) |
  | | round trip | 24555 | 44259 (1.80×) | 26819 (1.09×) |

  - **Hiding the library costs nothing measurable.** Before the timestamp change was added, the
    `ParamTree` prototype's parse and parse+access times matched the plain Boost.JSON prototype
    to within 2%.
  - **The per-frame message is now about 3× faster than with RapidJSON.** A `frame_ready` round
    trip takes 1.0 µs, against 3.3 µs for RapidJSON. Most of the gain comes from the timestamp
    and copy changes described below.
  - **Encoding is faster than RapidJSON for every message,** at 0.19–0.49× of its time.
  - **Parsing large messages is the one area still slower than RapidJSON,** at 1.0–1.8× its
    time. This comes from Boost.JSON's parser, not from `ParamTree`.
- **Compile time for code that includes `IpcMessage.h`.** This includes every plugin.

  | Implementation | Compile time | Preprocessed lines |
  |---|---:|---:|
  | RapidJSON | 1.49 s | 172k |
  | nlohmann | 1.88 s | 161k |
  | Boost.JSON prototype | 1.24 s | 158k |
  | **ParamTree prototype** | **0.87 s** | 128k |

  Most of the remaining time is Boost date_time.

### Timestamp and copy changes

Two changes to `IpcMessage` in the prototype are independent of which JSON library is used.
Either could also be applied to the current RapidJSON code.

#### Hand-written timestamp formatting and parsing

**Why change it**

- **Every message pays for it, twice.** Each `IpcMessage` carries an ISO 8601 timestamp such as
  `2026-12-15T10:30:00.123456`. It is formatted on every `encode()` and parsed on every receive.
  The busiest messages are the per-frame `frame_ready` and `frame_release` notifications, so
  this cost is paid for every frame, in both processes.
- **Boost's functions are general-purpose and slow.** odin-data uses Boost date_time:
  - `to_iso_extended_string()`, which formats through iostream and locale machinery;
  - `parse_delimited_time()`, which splits the string and converts each field with
    `lexical_cast`.

  Both are built to handle many formats and locales. Together they took about 1.4 µs per
  message round trip.
- **They had become the largest cost on the per-frame path.** After the JSON work in the
  prototype, timestamp handling was about two-thirds of a `frame_ready` encode and about half of
  a `frame_ready` parse. A faster JSON library cannot reduce that.
- **The format is fixed and simple.** It is 19 characters, plus an optional fraction of up to 6
  digits. Writing and reading it directly needs little more than digit arithmetic.

**How it works** (`detail/Timestamp.h`, `Timestamp.cpp`)

- **Identical output.** Formatting produces byte-for-byte the same text as
  `to_iso_extended_string()`. That includes leaving out the fraction when it is zero, and Boost's
  own text for special values such as `not-a-date-time`. Nothing that reads odin-data messages
  sees any difference.
- **Identical parsing.** A fast path handles the canonical form only:
  `YYYY-MM-DDTHH:MM:SS`, optionally followed by 1–6 fractional digits, with every field in range
  and a valid date. This covers everything odin-data produces. It also covers Python's
  `datetime.isoformat()`, which leaves out the fraction when microseconds are zero. Any other
  input is handed to Boost's `parse_delimited_time()`, so Boost's more lenient behaviour is kept
  exactly. For example, Boost accepts single-digit fields, rolls hour 25 over into the next day,
  and truncates extra fractional digits.
- **Same stored type.** The timestamp is still stored as a Boost `ptime`, so
  `get_msg_timestamp()` and `get_msg_datetime()` behave as before. The clock call
  (`microsec_clock::local_time()`, about 80 ns) is unchanged.

**How it was verified.** The tests compare the new code directly against Boost:

- formatting of 200,000 random timestamps, including 10% with a zero fraction, plus the special
  values;
- parsing of 200,000 canonical timestamps. Each must take the fast path and give the same `ptime`
  as Boost.
- 16 edge cases, each with its expected path (fast or fallback). They include the
  non-canonical inputs Boost accepts and inputs both must reject: invalid dates, time zones and
  other formats.
- 100,000 randomly corrupted timestamps (characters replaced, deleted or inserted). Each must
  give the same result as Boost, including failing where Boost fails. 8,245 of them happened to
  take the fast path.

All of them matched.

**Result**

| step | Boost date_time | hand-written |
|---|---:|---:|
| format a timestamp | ~605 ns | ~75 ns |
| parse a timestamp | ~754 ns | ~24 ns |

In `encode()`, the timestamp is now written straight into the output buffer, so even the 75 ns
spent allocating a separate string is avoided.

#### Removing copies from encoding

**Why change it**

- **`encode()` copied every parameter.** The first two prototypes built a temporary document
  for each message: the header fields plus a copy of the whole params tree. They then serialised
  that document. Copying a tree allocates memory for every value in it, so the cost grows with
  message size. As a result, the earlier Boost.JSON prototype took 1.2–1.7× as long as RapidJSON
  to encode the larger messages.
- **`encode_params(path)` copied the subtree.** It made a copy of the requested subtree as a
  `ParamTree` just to serialise it. It is used, for example, to save configurations that are
  stored and later replayed ([FrameProcessorController.cpp:446](https://github.com/odin-detector/odin-data/blob/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33/cpp/frameProcessor/src/FrameProcessorController.cpp#L446)),
  and by DPDK plugins reporting their configuration.

**How it works**

- **`encode()`** writes the header text directly into the output string. The message type and
  value names come from fixed tables and the timestamp format needs no escaping. It then streams
  the params tree into the same string with Boost.JSON's incremental serializer, without copying
  the tree or building an intermediate string.
- **`encode_params(path)`** finds the node at the path inside the tree and serialises it in
  place.
- **Copies that remain are deliberate.** `get_param<ParamTree>()` and `subtree()` return an
  independent copy, which matches the deep copy the current `IpcMessage(const Value&)`
  constructor makes. `update(const IpcMessage&)` copies values from the other message, which has
  to stay unchanged.

**Result**

- `encode()` takes 0.19–0.49× of RapidJSON's time on all three test messages.
- `encode_params(path)`:

  | Subtree | Copy, then serialise | In place |
  |---|---:|---:|
  | 300-byte subtree | 1.38 µs | 0.63 µs (2.2× faster) |
  | 3 KB subtree | 15.2 µs | 4.9 µs (3.1× faster) |

#### Combined effect on the ParamTree prototype

Median ns per operation, before and after the two changes:

| message | operation | before | after | change |
|---|---|---:|---:|---:|
| frame_ready | build+encode | 1371 | 678 | −51% |
| | encode | 900 | 271 | −70% |
| | parse | 1525 | 648 | −58% |
| | parse+access | 1664 | 782 | −53% |
| | round trip | 2553 | 997 | −61% |
| configure | encode | 1881 | 1236 | −34% |
| | parse | 4628 | 3705 | −20% |
| | round trip | 6698 | 5027 | −25% |
| status | encode | 7115 | 6306 | −11% |
| | parse | 20805 | 19966 | −4% |
| | round trip | 28623 | 26819 | −6% |

Even before these two changes, the prototype's `encode()` serialised the params in place. So the
"before" column already includes most of the copy saving, and the difference shown here is mostly
the timestamp change. As expected, the fixed cost of about 1.4 µs per round trip matters most for
small messages: it cut 61% from a `frame_ready` round trip, but only 6% from the large status
message.

**Lessons from building the prototype**

- **Doubles are written in exponent form.** Boost.JSON writes `2.5` as `2.5E0`. This is valid
  JSON and values round-trip exactly, but the text differs from RapidJSON's output. Check that
  external consumers parse JSON numbers properly (Python's `json` module does) rather than
  matching the text.
- **Boost.JSON's `object::erase(key)` does not keep member order.** It moves the last member into
  the gap. `stable_erase` keeps the order and is what the prototype now uses. It exists in 1.83.
- **Supported types must be instantiated explicitly.** `get<T>`/`set<T>` are instantiated in
  `ParamTree.cpp` for the supported types. A trait checked with `static_assert` turns an
  unsupported type into a clear compile-time error instead of a link error. Code can no longer
  add its own conversions for other types, which matches what odin-data supports today.
- **Subtrees are returned as copies.** This matches the current cost, because
  `IpcMessage(const Value&)` already makes a deep copy. A view type that refers to the tree
  without copying could be added later if profiling shows a need.
- **No allocation for an unused tree.** A default-constructed `ParamTree` allocates nothing until
  a value is set, so a message with no parameters costs no allocation for its tree. A moved-from
  tree behaves as a usable empty object.

### A second backend: RapidJSON for Ubuntu 22.04

**Why.** Because `ParamTree` hides the JSON library from every public header, the library can
differ between platforms without downstream code noticing. Ubuntu 22.04 has no usable Boost.JSON,
but odin-data already carries a copy of RapidJSON. So 22.04 can keep RapidJSON inside `ParamTree`,
while every later release uses its system Boost.JSON (1.83 or later). This avoids building Boost
from source, and it avoids shipping a renamed Boost copy.

**How the code is split.** The prototype is now organised as shared code plus one directory per
backend. A backend is chosen at build time: `make BACKEND=boostjson` (the default) or
`make BACKEND=rapidjson`. In CMake the choice would follow from
`find_package(Boost 1.83 COMPONENTS json)`.

| Part | Files | Lines |
|---|---|---:|
| Public headers, `IpcMessage`, `ParamContainer`, timestamps, path handling | `*.h`, `*.cpp`, `detail/` | ~1,150 |
| Boost.JSON backend | `boostjson/` (`ParamTreeImpl.h`, `ParamTree.cpp`, `Codec.cpp`) | ~540 |
| RapidJSON backend | `rapidjson/` (same three files) | ~710 |
| Tests (shared by both backends) | `test_*.cpp` | ~1,360 |

A backend provides the `ParamTree` member functions and three codec functions declared in
`detail/Codec.h`: parse a message, parse a tree, and append a tree's JSON text to a string.
`IpcMessage`, `ParamContainer`, the timestamp code and path parsing are written once, with no
JSON library in them. The RapidJSON backend stores values with `CrtAllocator` (plain
`malloc`/`free`), not RapidJSON's default memory pool. The pool frees nothing until its document is
destroyed, so a long-lived tree that is updated over and over would keep growing.

**Making the two backends behave the same.** The same test suite runs against both:
`make test-all`. A new `BackendParity` suite pins down each place where the two libraries differ
by default and the behaviour `ParamTree` guarantees:

| Behaviour | Boost.JSON default | RapidJSON default | `ParamTree`, both backends |
|---|---|---|---|
| Doubles round-trip exactly | No, ~29% of random doubles change | No, ~34% change | Yes: `number_precision::precise` / `kParseFullPrecisionFlag`. See below. |
| Invalid UTF-8 in input | Rejected | Accepted | Rejected (`kParseValidateEncodingFlag`) |
| Duplicate keys in an object | Last value kept, in the first key's position | All copies kept; lookups find the first | Boost.JSON's rule; the RapidJSON backend collapses duplicates after parsing |
| NaN and infinity | Written as `null` and `1e99999` | Writer fails | Rejected by `set()` |
| Kind of a small unsigned integer | `uint64` | Both `int64` and `uint64` | Decided by value: `Int` if it fits in `int64` |
| Numeric conversions on `get<T>` | `value_to` rules | Unchecked | Boost.JSON's rules, hand-written for RapidJSON. For example, 3.0 can be read as `int` but 3.5 cannot, and −1 cannot be read as `unsigned`. |
| Member order after `erase` | Not kept by `erase`; kept by `stable_erase` | Kept by `EraseMember`; not kept by `RemoveMember` | Kept |
| Strings, integers, escapes, member order | Same text | Same text | Same text |
| Parse errors | Error and offset | Error and offset | Same message format, with offset |

Two differences remain, both in the text written for values and both valid JSON:

- **Doubles:** `2.5E0`, `1E-7` and `-0E0` from Boost.JSON, against `2.5`, `1e-7` and `-0.0` from
  RapidJSON. They parse back to the same values.
- **Control characters:** Boost.JSON writes `\u001f`, RapidJSON writes `\u001F`, because its hex
  digits are hard-coded upper case. odin-data never sends control characters.

Matching other behaviour costs very little code. The hand-written numeric conversions are about
70 lines, and collapsing duplicate keys is about 50.

#### Number precision: a problem in current odin-data too

Building the parity tests showed that **neither library parses doubles exactly by default**:

- Boost.JSON's default parser changed about 29% of random-bit-pattern doubles and about 10% of
  values drawn uniformly from ±1e6, in the last digit.
- RapidJSON's default `Parse()`, which current odin-data uses, changed about 34% of random-bit
  doubles.

So today a double that odin-data encodes and then parses can come back very slightly different.
Both libraries have an exact mode, Boost.JSON's `number_precision::precise` (1.83 or later) and
RapidJSON's `kParseFullPrecisionFlag`. With either, 100,000 random doubles all round-trip exactly.
Both backends use the exact mode. It costs little on odin-data messages, because they contain few
doubles: 2–4% of parse time with Boost.JSON and 3–8% with RapidJSON.

#### Speed

Median ns per operation, with the ratio against current odin-data in brackets. "ParamTree,
Boost.JSON" includes exact number parsing and `stable_erase`. These made it up to 4% slower than in
the earlier table.

| message | operation | RapidJSON (current) | ParamTree, Boost.JSON | ParamTree, RapidJSON |
|---|---|---:|---:|---:|
| frame_ready | build+encode | 2959 | 682 (0.23×) | 602 (0.20×) |
| | encode | 1408 | 289 (0.21×) | 303 (0.21×) |
| | parse | 1768 | 679 (0.38×) | 902 (0.51×) |
| | parse+access | 1902 | 813 (0.43×) | 1026 (0.54×) |
| | round trip | 3318 | 1034 (0.31×) | 1241 (0.37×) |
| configure | build+encode | 38595 | 13570 (0.35×) | 12561 (0.33×) |
| | encode | 3602 | 1245 (0.35×) | 2325 (0.65×) |
| | parse | 3592 | 3916 (1.09×) | 4953 (1.38×) |
| | parse+access | 130894 | 7636 (0.06×) | 8607 (0.07×) |
| | round trip | 7351 | 5282 (0.72×) | 7453 (1.01×) |
| status | build+encode | 156221 | 64773 (0.41×) | 60455 (0.39×) |
| | encode | 12951 | 6307 (0.49×) | 11614 (0.90×) |
| | parse | 11364 | 20777 (1.83×) | 22824 (2.01×) |
| | parse+access | 271095 | 47557 (0.18×) | 50605 (0.19×) |
| | round trip | 24552 | 27515 (1.12×) | 35044 (1.43×) |

A second run agreed with this one to within 5% on every row.

- **On 22.04, the RapidJSON backend is faster than current odin-data for almost everything.**
  The per-frame round trip takes 1.24 µs against 3.32 µs (2.7× faster). Building messages and
  reading values out of them are 2.5–15× faster. Encoding is faster for every message.
- **It is slightly faster than the Boost.JSON backend at building messages,** and up to 30%
  slower at parsing. Encoding the larger messages takes nearly twice as long.
- **Parsing large messages is about 2× slower than current odin-data.** This is the cost of
  matching Boost.JSON's behaviour. For the 4 KB status message:

  | RapidJSON parse of the status message alone | ns |
  |---|---:|
  | Default flags, memory pool (what current odin-data does) | 9,300 |
  | + exact doubles | 10,100 |
  | + UTF-8 validation | 14,500 |
  | + `CrtAllocator` instead of the memory pool | 16,700 |

  The full `IpcMessage` parse takes 22,800 ns. The remaining ~6 µs covers collapsing duplicate
  keys, extracting the message fields and building the tree; it was not broken down further.
  UTF-8 validation is the largest single cost. Dropping it on 22.04 would save about 4 µs on this
  message, but invalid input would then be accepted on one platform and rejected on the other.
  At odin-data's message rates, parsing a 4 KB message in 23 µs instead of 11 µs does not matter.
  We recommend keeping the backends identical.

**Costs of a second backend**

- **Two backends to test.** CI must build and test both. The 22.04 job would cover the
  RapidJSON backend and every other job the Boost.JSON one. The parity suite catches drift
  between them.
- **RapidJSON stays in the tree** until 22.04 is dropped. It is used only inside the OdinData
  library. It no longer needs to be installed for downstream code, and it never appears in a
  public header. The local Ubuntu 26 fix (commit `e8bf76d4`) still applies.
- **When 22.04 is dropped,** delete `rapidjson/` and the vendored headers. No other code changes.

### Costs and risks

- **The API must cover what downstream code does with raw values.** We checked only odin-data
  and `odin-data-dpdk`; other detector repositories have not been checked. The DPDK patterns
  (path lookup, `HasMember`, `operator[]`, looping over arrays) are covered by `has`, `subtree`,
  `names` and `elements`. That has been shown in tests, not yet by porting the DPDK code.
- **More work up front than an alias.** It needs the tree type and its tests, the
  `ParamContainer` port, and an API review across the downstream repositories. The prototype
  shows the scale of that work.
- **The Kafka header is built per frame.** It moves from RapidJSON's streaming writer to building
  and serialising a tree. It has no timestamp, so expect less than the 678 ns that building and
  encoding a `frame_ready` message now takes.
- **The timestamp fallback relies on Boost.** Non-canonical timestamps still go through Boost
  date_time, so its behaviour stays part of the contract. If that leniency is not needed, a later
  step could reject non-canonical input and drop the fallback, but that would be a behaviour
  change.

## Conclusions

1. **Adopt Boost.JSON, with Boost 1.83 or later as the minimum.** It is as fast as or faster
   than the current code on the per-frame path, and much faster for building and reading
   messages. Its conversions are checked exactly. It also replaces a library we keep a copy of
   without adding a new dependency. 1.83 is needed for exact number parsing; Ubuntu 24.04 ships
   it.
2. **For Ubuntu 22.04, either drop it or keep RapidJSON as a second `ParamTree` backend.** The
   [backend prototype](#a-second-backend-rapidjson-for-ubuntu-2204) passes the same tests as the
   Boost.JSON backend. Downstream code cannot tell the two apart, except for the text of doubles,
   and it is faster than the current code everywhere except parsing large messages. It needs no
   new third-party code and is deleted when 22.04 goes. This replaces building Boost from source
   or shipping a renamed Boost copy, which are now fallbacks. nlohmann::json is needed only if
   `ParamTree` itself is rejected.
3. **Do not use simdjson.** It cannot edit documents and has only limited support for writing
   JSON.
4. **Whichever library we choose, put it behind `ParamTree`.** Use the library-neutral
   [`ParamTree`](#refactoring-design-a-library-neutral-parameter-tree) rather than an
   `IpcMessage::json` alias. Rebuild `IpcMessage` as a message envelope around a `ParamTree`, and
   `ParamContainer` as a typed layer over it.
   - The prototype shows that hiding the library costs nothing measurable.
   - Code that includes `IpcMessage.h` compiles about 40% faster.
   - Downstream code changes once and is unaffected by later changes of library.
   - Before fixing the API, review downstream repositories other than `odin-data-dpdk`.
5. **Parse numbers exactly.** Both libraries' default parsers can change the last digit of a
   double, and current odin-data is affected today. Use `number_precision::precise` or
   `kParseFullPrecisionFlag`; it costs 2–8% of parse time on our messages. See
   [Number precision](#number-precision-a-problem-in-current-odin-data-too).
6. **Also, whichever library we choose, adopt the
   [timestamp and copy changes](#timestamp-and-copy-changes).**
   - Hand-written timestamp formatting and parsing gives results identical to Boost date_time,
     and takes about 1.4 µs off every message round trip.
   - `encode()` and `encode_params()` should serialise in place rather than copying.

   Together these make the prototype's per-frame round trip about 3× faster than the current
   code (1.0 µs against 3.3 µs). They could also be applied to the current RapidJSON
   implementation on their own, ahead of the migration.

## Reproducing the results

Links to odin-data source in this note point to commit
[`a9535d7e`](https://github.com/odin-detector/odin-data/tree/a9535d7e6bd2dd34bb93377004836d7d5ae6ac33)
on `master`, against which the line numbers were checked.

The commands below run from the directory holding this note (the `sandbox`). Most of it needs
only Boost and builds anywhere. Two parts need an odin-data checkout, for its `cpp/common`
directory: the RapidJSON `ParamTree` backend, and the benchmark, whose baseline is odin-data's
own `IpcMessage`. They find it at `../../cpp/common` when the sandbox sits inside odin-data. If
it is somewhere else, set `ODIN_COMMON`:

```sh
export ODIN_COMMON=/path/to/odin-data/cpp/common   # only if not inside an odin-data checkout

make -C ipcmessage_nlohmann test        # fetches the nlohmann header the first time
make -C ipcmessage_boostjson test
make -C paramtree test                  # ParamTree prototype tests (Boost.JSON backend)
make -C paramtree test BACKEND=rapidjson    # ... with the RapidJSON backend
make -C paramtree test-all              # both backends
make -C paramtree check-headers         # no JSON library in any public header
make -C paramtree sanitize BACKEND=rapidjson    # tests under AddressSanitizer + UBSan
make -C paramtree test ARGS='--run_test=Timestamp --log_level=message'   # timestamp timings
cd bench
make run                                # builds all five, prints the comparison table
make run CPU=5 BENCH_ARGS='--time-ms 100 --repeats 5'
make clean && make run OPT='-O3 -march=native'
make compile-stats
```

Raw results are written to `bench/build/results.csv`.
