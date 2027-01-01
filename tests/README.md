# Core tests (no Skyrim needed)

`core_tests.cpp` builds mock ESM/ESP/ESL files and runs the real parser, road database, router and encounter planner on them. It covers overrides between plugins, light plugins, compressed records, disabled references, a road blocked by rock, the cache, and corrupted or truncated files.

Not covered here: everything that needs the game (fast travel hooks, spawning, combat, menu).

```text
g++ -std=c++23 -O1 -I ../src core_tests.cpp ../src/PluginIndex.cpp ../src/RoadDatabase.cpp ../src/RoadRouter.cpp ../src/Planner.cpp ../src/PackRules.cpp -lz -o core_tests
./core_tests
```
