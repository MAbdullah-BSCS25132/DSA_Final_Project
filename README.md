# StudyRAG

A C++17 project developed as part of the Data Structures and Algorithms course.

## Build

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Website

The website is plain HTML, CSS and JavaScript in frontend/. Start the C++ server first, then:

    python3 -m http.server 5500 --directory frontend

Open http://localhost:5500. If the C++ server runs on another machine, write its address in frontend/config.js.

## AI use

The website in frontend/ was written with Claude (AI) and tested against our C++ server.
Claude also wrote the code that picks which sentence to show under an answer (backend/engine/Engine.cpp)
and the room delete and join code changes (backend/core/Rooms.h, backend/core/Docs.h, backend/http/Api.cpp).
