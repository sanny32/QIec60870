# QIec60870

A C++17 and Qt 6 library for IEC 60870-5-101 and IEC 60870-5-104.

**Status** · Initial API skeleton. Wire encoding and communication are still pending.

| Module | Scope |
| --- | --- |
| QtIec60870Core | Shared ASDUs, information objects, addressing, quality, timestamps and services |
| QtIec101 | Serial link, master and slave |
| QtIec104 | TCP connections, APCI, client, server and sessions |

## Build

Requires CMake 3.21+ and Qt 6 with Core, SerialPort and Network.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## License

[MIT](LICENSE)
