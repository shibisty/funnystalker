# GameNetworkingSockets и protobuf в engine.sln

net176 (I2). Транспорт `xrNetServer` (GameNetworkingSockets 1.6.0 поверх
protobuf 21.12) собирается проектами решения:

* `Externals/protobuf-proj/libprotobuf.vcxproj` — полная libprotobuf
  (GNS пользуется рефлексией, lite не хватает);
* `Externals/GameNetworkingSockets-proj/GameNetworkingSockets.vcxproj` —
  статическая GNS, криптография — OpenSSL из `sdk/` (`libcrypto.lib`,
  `libcrypto-3-x64.dll` рядом с движком), ICE включён.

Списки файлов и определения взяты из проектов, которые генерирует CMake этих
версий, — сборка та же, что раньше делал `tools/deps/build_net2.cmd`, только
в той же конфигурации и тем же тулчейном, что и движок.

## Сгенерированный protobuf-код

`generated/*.pb.cc`, `generated/*.pb.h` получены `protoc` 21.12 из
`Externals/GameNetworkingSockets/src/common/*.proto`. `protoc` в решении не
собирается: код меняется только вместе с GNS или protobuf. После обновления
любого из подмодулей:

```
protoc --proto_path=Externals/GameNetworkingSockets/src/common ^
       --cpp_out=Externals/GameNetworkingSockets-proj/generated ^
       steamnetworkingsockets_messages.proto ^
       steamnetworkingsockets_messages_certs.proto ^
       steamnetworkingsockets_messages_udp.proto
```

Версия `protoc` обязана совпадать с `Externals/protobuf` (заголовки
проверяют `PROTOBUF_VERSION`). `protoc` 21.12 — релиз protobuf v21.12
(`protoc-21.12-win64.zip`) или сборка `Externals/protobuf` через CMake с
`protobuf_BUILD_PROTOC_BINARIES=ON`.

Версии подмодулей не поднимаются автоматически (`.github/dependabot.yml`):
protobuf 21.12 — последняя без abseil; при подъёме GNS сверить список
файлов с его `src/CMakeLists.txt`.

CMake-сборка (Linux и др.) этими проектами не пользуется: там GNS
собирается из подмодуля (`Externals/CMakeLists.txt`) с системными protobuf и
OpenSSL.
