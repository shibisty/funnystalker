# net378 (B3.1, doc/assets_plan.md): консольный инструмент конвейера ресурсов (level.b3).
add_executable(xrAssetsBuild main.cpp)
target_link_libraries(xrAssetsBuild PRIVATE xrAssets)
