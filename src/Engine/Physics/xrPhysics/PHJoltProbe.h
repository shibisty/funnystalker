#pragma once
// net243 (P2.2, doc/physics_plan.md §2.6): замер статики уровня на Jolt при загрузке
// уровня - ключ -ph_jolt_static. Строит (или берёт из cdb_cache) сетку Jolt из той же
// модели CDB, что у ODE, и сравнивает лучи Jolt с лучами CDB. Игра Jolt не использует:
// мир замера создаётся и разрушается здесь же.
class CObjectSpace;

void ph_jolt_static_probe(CObjectSpace& object_space);
