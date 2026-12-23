# symfind

`symfind` is a C++20 command-line tool that locates function and object symbols in ELF files and static archives. Use it to find which library defines a symbol, locate an importing object, or search for a C++ name across a directory tree. Build a reusable compressed index for repeated lookups, or search a tree directly with `free_run`.

## Install a release

Linux x86-64 releases include a Debian package and a portable archive with the statically linked executable. [GitHub Releases](https://github.com/thesudoer2/symfind/releases/latest).

For Debian or Ubuntu, install the downloaded package. It places the executable in `/usr/bin`, installs the default configuration, and creates the database directory.

```sh
sudo apt install ./symfind_0.2.0_amd64.deb
symfind --version
```

To run from an extracted directory, download the corresponding archive and unpack it. The sample configuration is under `share/doc/symfind/examples/`. Pass your own configuration with `--config` to choose where to store the database.

```sh
tar -xzf symfind-0.2.0-linux-x86_64.tar.gz
./symfind-0.2.0-linux-x86_64/bin/symfind --version
```

## Build on Linux

The project uses Linux `procfs`, POSIX file APIs, and libelf. The build requires CMake 3.22 or newer and a C++20 compiler and standard library with `std::format`. The GCC build is supported by CI. Ordinary binaries use static runtime dependencies. Sanitizer builds use the system allocator and dynamic sanitizer runtimes.

On Ubuntu or Debian, install build tools and the system libraries, then install Conan 2 and gcovr in a Python environment.

```sh
sudo apt-get update
sudo apt-get install -y cmake g++ ninja-build libelf-dev zlib1g-dev python3-venv util-linux
python3 -m venv "$HOME/.venvs/symfind"
. "$HOME/.venvs/symfind/bin/activate"
python -m pip install 'conan>=2,<3' 'gcovr>=7,<9'
conan profile path default >/dev/null 2>&1 || conan profile detect
```

`conanfile.txt` pins RE2, RapidFuzz, Zstandard, gperftools, unordered_dense, robin_hood, tl::expected, nlohmann/json, and GoogleTest. Prepare the dependency packages once. CMake maps Debug and RelWithDebInfo configurations to those Release packages while applying the requested build flags to project code.

```sh
conan install . --output-folder build_deps --build=missing \
  -s:h build_type=Release -s:h compiler.cppstd=20 \
  -c 'tools.cmake.cmaketoolchain:user_presets='

cmake -S . -B build_release -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build_deps/conan_toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON
cmake --build build_release --parallel 2

cmake -S . -B build_debug -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build_deps/conan_toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_MAP_IMPORTED_CONFIG_DEBUG=Release \
  -DENABLE_TESTS=ON
cmake --build build_debug --parallel 2
```

The CLI is `build_release/src/symfind` or `build_debug/src/symfind`. For `RelWithDebInfo`, pass `-DCMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO=Release` with a separate build directory. CMake uses `ccache` when available.

| CMake option | Default | Purpose |
| --- | --- | --- |
| `ENABLE_TESTS` | `OFF` | Build and register the GoogleTest executables |
| `ENABLE_COVERAGE` | `OFF` | Instrument a GCC Debug build and add the `coverage` target |
| `ENABLE_BENCHMARKS` | `OFF` | Add the performance workloads and `benchmark_symfind` target |
| `SYMFIND_SANITIZER` | `none` | Select `address` for ASan plus UBSan, or `thread` for TSan |
| `SYMFIND_VERSION` | `0.2.0` | Set the version reported by the CLI and used by release builds |

### Package a release

Run the packaging script after a Release build. It requires `dpkg-deb` and GNU `tar`. Use the version reported by the executable.

```sh
bash scripts/package-release.sh 0.2.0 build_release/src/symfind build_release/packages
```

Pushing a tag in the form `vMAJOR.MINOR.PATCH` runs the Release test suite, checks both packages, and attaches them to a GitHub release. The tag supplies the version reported by the released executable.

## Search a sample object

Run these commands from the repository root after building Release.

```sh
mkdir -p build_release/demo
printf 'int demo_imported(void); int demo_exported(void) { return demo_imported(); }\n' |
  cc -x c -c -o build_release/demo/sample.o -

cat > build_release/demo/symfind.conf <<'JSON'
{
  "database_path": "build_release/demo/symbols.db",
  "database_scan_path": "build_release/demo"
}
JSON

build_release/src/symfind --config build_release/demo/symfind.conf -m build_db
build_release/src/symfind --config build_release/demo/symfind.conf demo_exported
build_release/src/symfind --config build_release/demo/symfind.conf -r '^demo_.*' --symbol-visibility both
build_release/src/symfind --config build_release/demo/symfind.conf -f demo_exproted
build_release/src/symfind --config build_release/demo/symfind.conf \
  -m free_run -s build_release/demo --symbol-visibility runtime demo_imported
```

| Option | Behavior |
| --- | --- |
| `-m, --running-method build_db` | Scan the configured root and create or update the database |
| `-m, --running-method read_db` | Query the saved index. This is the default mode. |
| `-m, --running-method free_run` | Scan and query files in one run |
| `--search-type default` | Match the entire, case-sensitive name |
| `-r, --regex` or `--search-type regex` | Search names with an RE2 pattern. Use anchors for full-name matching. |
| `-f, --fuzz` or `--search-type fuzzy` | Match names with RapidFuzz at a similarity score of 80 or higher |
| `--symbol-visibility defined\|runtime\|both` | Select defined symbols, undefined references, or both. The default is `defined`. |
| `-s, --scan-path <path>` | Override the scan root in `free_run` |
| `--no-demangle` | Search raw, mangled symbol names in `free_run` |
| `--config <path>` | Load a specific configuration file |
| `-d, --debug` | Show candidate counts, incremental reuse, and skipped ELF inputs on stderr |
| `-v, --version` and `-h, --help` | Print the version or usage without loading configuration |

Queries print the path, name, definition status, symbol table source, type, binding, and ELF visibility. A failed operation or a database query with no matching name returns exit status 1.

## Configuration

The default configuration file is `/etc/symfind/symfind.conf`. Use [the supplied configuration](conf/symfind.conf) as a starting point for a filesystem-wide index. Pass `--config` to use a developer-owned file. Relative paths in the configuration resolve from the shell's working directory. The database's parent directory must exist.

The configuration is a JSON object with string values.

| Key | Default | Meaning |
| --- | --- | --- |
| `database_path` | `/var/lib/symfind/symfind.db` | Database file to read or replace |
| `database_scan_path` | `/` | Directory to scan |
| `prune_bind_mounts` | `"false"` | Skip bind-mounted duplicates found in `/proc/self/mountinfo` |
| `debug_pruning` | `"false"` | Print filesystem pruning diagnostics |
| `prunefs` | Empty | Whitespace-separated filesystem types to skip at mount boundaries |
| `prunepaths` | Empty | Whitespace-separated absolute directory paths to skip |
| `prunenames` | Empty | Whitespace-separated directory basenames to skip |

The scanner considers regular files named with `.o`, `.a`, or `.so` suffixes, including numeric versions such as `libsample.so.2.1`. Symbol data comes from `.symtab` and `.dynsym` when present. C++ names are demangled by default.

## Architecture and APIs

Implementation files under `src/` and public headers under `include/symfind/` use the same module layout. CMake compiles production objects once per configuration and links them into the CLI and the test runners.

| Module | Responsibility and entry points |
| --- | --- |
| `config` | `ConfigParser::parse` loads settings, and `parse_arguments` interprets CLI flags |
| `filesystem` | `FSScanner::scan` discovers candidates, with directory, file, mount and memory-map helpers |
| `elf` | `parse_symtables` visits ELF symbol tables and archive members with caller-supplied store and filter callbacks |
| `core` | `SymFinder` searches directly, the string comparators match names, and `TrigramBuilder` and `DictionaryBuilder` prepare index data |
| `database` | `DatabaseBuilder::build` writes the index, and `DatabaseReader::find_symbol_references` returns matching paths and metadata |
| `utils` | Shared thread partitioning, timing, logging, and symbol filtering |

`test/` mirrors the implementation modules. `benchmark/` contains optional workloads. `cmake/` contains build, coverage, and sanitizer configuration. The public headers are usable by other targets within the project, and the repository builds a single production CLI.

### Program flow

```mermaid
flowchart TD
    Start["Parse CLI flags"] --> Early{"Help or version?"}
    Early -->|Yes| Print["Print and exit"]
    Early -->|No| Config["Load JSON configuration"]
    Config --> Mode{"Running method"}
    Mode -->|read_db| Load["Map, validate and decompress database"]
    Load --> Lookup["Select symbol names and resolve file references"]
    Mode -->|build_db or free_run| Scan["Scan root and apply pruning"]
    Scan --> Write{"Database build?"}
    Write -->|Yes| Reuse["Reuse matching fingerprints and parse remaining ELF files"]
    Reuse --> Publish["Write and publish replacement database"]
    Write -->|No| Live["Parse ELF files and filter symbols"]
    Lookup --> Results["Print matching paths and metadata"]
    Live --> Results
```

### On-disk database

The file starts with a fixed header containing the magic number, version, byte offsets and lengths. It is followed by the serialized configuration, an optional trained Zstandard dictionary, compressed blocks, and in version 0.2 a fingerprint array. Index records point into byte buffers by offset and length. String buffers may use the dictionary. Trigram slots and postings are stored as two compressed blocks.

```mermaid
flowchart LR
    Header["Database header"] --> Files["File table"]
    Header --> Paths["Path table"]
    Header --> Symbols["Symbol index"]
    Header --> Trigrams["Trigram slots and postings"]
    Header --> Config["Configuration and optional dictionary"]
    Trigrams -->|"Posting contains symbol IDs"| Symbols
    Symbols -->|"Name offset and length"| Names["Symbol name bytes"]
    Symbols -->|"Metadata offset and length"| Refs["SymbolRef records"]
    Refs -->|"file_id plus symbol metadata"| Files
    Files -->|"Filename offset and length"| Basenames["Filename bytes"]
    Files -->|"path_id"| Paths
    Paths -->|"Offset and length"| Directories["Directory bytes"]
    Files -->|"Same file ID"| Fingerprints["File fingerprint array"]
```

During indexing, each discovered file gets a file ID and each distinct directory gets a path ID. A `SymbolRef` stores the file ID with the definition flag, source table, type, binding, visibility, and byte offset. The offset is relative to the ELF file or archive member where representable. Zero also represents symbols without a file-backed position, such as undefined references or `.bss` symbols.

The exact reader intersects postings for the query's padded trigrams, then checks the full symbol name. Regex and fuzzy searches evaluate names across the symbol index. Accepted references follow `file_id` into the filename table and `path_id` into the directory table to reconstruct the stored path.

An update rescans the tree and reuses records for paths whose device, inode, size, nanosecond mtime, and nanosecond ctime match the last successful parse. It remaps those references to current file IDs. Added and changed files are parsed, and removed files disappear from the new index. The builder writes to a sibling temporary file and renames it over the database after a successful write. New database files are private to the creator, and rebuilds preserve an existing regular database file's permission bits. Version 0.1 files remain readable and require a full parse on their first rebuild. The database uses native binary records and 32-bit block offsets.

### Build and lookup sequence

```mermaid
sequenceDiagram
    actor User
    participant CLI
    participant Scanner as FSScanner
    participant Builder as DatabaseBuilder
    participant ELF as ELF parser
    participant DB as Database file
    participant Reader as DatabaseReader

    User->>CLI: build_db
    CLI->>Scanner: Scan configured root
    Scanner-->>CLI: Candidate files and path IDs
    CLI->>Builder: Build index
    Builder->>DB: Read available fingerprints and symbols
    DB-->>Builder: Previous records
    Builder->>ELF: Parse new and changed files
    ELF-->>Builder: Names and symbol metadata
    Builder->>DB: Write temporary index and rename it
    CLI-->>User: Report build result

    User->>CLI: read_db with query
    CLI->>Reader: Look up query and apply filters
    Reader->>DB: Map and decompress blocks
    Reader->>Reader: Match names and resolve file paths
    Reader-->>CLI: Symbol references
    CLI-->>User: Print paths and metadata
```

## Tests

Each source module has its own GoogleTest executable under `test/` in the build tree. `symfind_tests` links the same test objects and runs the combined suite. CTest registers just the six module executables.

```sh
cmake --build build_debug --target symfind_test_database --parallel 2
build_debug/test/symfind_test_database

cmake --build build_debug --target symfind_tests --parallel 2
build_debug/test/symfind_tests
build_debug/test/symfind_tests --gtest_filter='CommandLineTest.*'

ctest --test-dir build_debug --output-on-failure --no-tests=error
ctest --test-dir build_debug -R filesystem --output-on-failure
```

The module target suffixes are `config`, `core`, `database`, `elf`, `filesystem`, and `utils`. ELF integration tests use `cc`, `c++`, and `ar` from `PATH` to build fixtures.

## Coverage and sanitizers

```sh
cmake -S . -B build_coverage -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build_deps/conan_toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_MAP_IMPORTED_CONFIG_DEBUG=Release \
  -DENABLE_TESTS=ON -DENABLE_COVERAGE=ON
cmake --build build_coverage --target coverage --parallel 2
```

The target resets the coverage counters and runs CTest before reporting line, function, and branch coverage. It prints a terminal summary and writes `summary.txt`, `index.html`, `coverage.xml`, and `coverage.json` under `build_coverage/coverage/`. The reports include production `src/` and `include/symfind/` code, including unexecuted production translation units.

Use separate Debug build directories for ASan plus UBSan and for TSan.

```sh
cmake -S . -B build_asan -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build_deps/conan_toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_MAP_IMPORTED_CONFIG_DEBUG=Release \
  -DENABLE_TESTS=ON -DSYMFIND_SANITIZER=address
cmake --build build_asan --parallel 2
ctest --test-dir build_asan --output-on-failure --no-tests=error

cmake -S . -B build_tsan -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build_deps/conan_toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_MAP_IMPORTED_CONFIG_DEBUG=Release \
  -DENABLE_TESTS=ON -DSYMFIND_SANITIZER=thread
cmake --build build_tsan --parallel 2
setarch "$(uname -m)" -R ctest --test-dir build_tsan --output-on-failure --no-tests=error
```

The `setarch` command gives TSan and its test subprocesses a stable address layout. Some containers restrict this process setting. [Upstream sanitizer issue](https://github.com/google/sanitizers/issues/1716).

## Performance workloads

```sh
cmake -S . -B build_release -DENABLE_BENCHMARKS=ON
cmake --build build_release --target benchmark_symfind --parallel 2
```

The workload measures a full build, an unchanged rebuild, and exact, regex, and fuzzy lookups against generated ELF files. It checks query results and reuse counts and prints median times. The dictionary workload also compares 128 KiB and 256 KiB limits using a held-out corpus. The 256 KiB dictionary reduced payload size by 508 bytes in the measured workload, while total dictionary-plus-payload size grew from 287,070 to 417,634 bytes. The default stays at 128 KiB.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| CMake cannot find a dependency | Provide the Conan toolchain path on the first configure. Set the imported configuration mapping when using Release dependencies with a Debug or RelWithDebInfo build. |
| Static libelf or zlib is missing | Install `libelf-dev` and `zlib1g-dev` for the architecture you are building. |
| The configuration fails to load | Check the file path passed to `--config` and use string values in the JSON object. |
| The database cannot open or has an unsupported version | Verify `database_path` and build a database with the current binary. |
| Lookup returns no match | Check spelling, definition filtering, and whether the scanned file retains a symbol table. |
| CTest finds zero tests | Configure with `-DENABLE_TESTS=ON` and build the module executables before running CTest. |

## Contributing

Use the repository's `.clang-format` and `.clang-tidy` settings. Add regression tests alongside the affected module, run CTest before submitting changes, and use the coverage and sanitizer builds for changes to parsing, persistence, or threading. See the [project checklist](TODO).

## License

[symfind is licensed under MIT](LICENSE).
