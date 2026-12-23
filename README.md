# StudyRAG

A C++17 project developed as part of the Data Structures and Algorithms course.

## Build

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
