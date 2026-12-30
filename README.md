# QIec60870

A C++17 and Qt 6 library for IEC 60870-5-101 and IEC 60870-5-104.

| Module | Scope |
| --- | --- |
| QtIec60870Core | Shared ASDUs, information objects, addressing, quality, timestamps and services |
| QtIec101 | Serial link, master and slave |
| QtIec104 | TCP, optional TLS, APCI, client, server and sessions |

## Build

Requires CMake 3.21+ and Qt 6 with Core, SerialPort and Network.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Enable the [examples](examples) with `-DQIEC60870_BUILD_EXAMPLES=ON`.
TLS requires Qt 6.4+ with SSL support and a working Qt TLS backend.
See the [API guide](docs/api.md) for configuration, diagnostics and examples.

## Installation

```sh
cmake --install build --prefix /path/to/prefix
```

Add the prefix to `CMAKE_PREFIX_PATH` in the consuming project.

```cmake
find_package(QIec60870 CONFIG REQUIRED COMPONENTS QtIec104)
target_link_libraries(myapp PRIVATE QIec60870::QtIec104)
```

## MIT License

Copyright (c) 2026 Alexandr Ananev

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
