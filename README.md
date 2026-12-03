# Ckit

Ckit is a C++ library for building language frontends around an incremental
syntax and semantic graph. It tracks source regions, typed facts, and the
dependencies that determine which rules to rerun after an edit. Consumers
provide the language rules and decide how to use the resulting facts.

## Build and install

Ckit requires CMake 3.31 or later and a GNU C++ compiler with C++26 reflection.
If the libogi package is unavailable, the build uses Git to fetch and build a
pinned libogi revision. In that case, installation includes both packages.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=/path/to/g++ \
  -DCMAKE_INSTALL_PREFIX=/path/to/ckit-install
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build
```

To use an installed libogi, set `CMAKE_PREFIX_PATH` to its install prefix.
To build against a local checkout, set `CKIT_LIBOGI_SOURCE` to its path.
Set `CKIT_FETCH_LIBOGI=OFF` to disable downloads, or `CKIT_FETCH_LIBOGI=ON`
to select the pinned revision regardless of installed packages. Use
`-DBUILD_TESTING=OFF` to build only the libraries. Set the environment variable
`CMAKE_BUILD_PARALLEL_LEVEL` to limit parallel jobs in nested builds.

## Consume the installed package

Include the installation prefix in `CMAKE_PREFIX_PATH`. If libogi was
installed separately, include its prefix too. Link either the incremental
graph core or the compiled grammar library.

```cmake
find_package(Ckit CONFIG REQUIRED COMPONENTS core grammar)
target_link_libraries(my_frontend PRIVATE ckit::grammar)
```

The public interfaces begin at [core.hpp](include/ckit/core.hpp) and
[grammar.hpp](include/ckit/grammar.hpp). See the
[effective input reader contract](EFFECTIVE-READER.md) for its callback,
lifetime, and revision semantics. See [LICENSE](LICENSE) for terms.
