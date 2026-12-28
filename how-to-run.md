# How to run StudyRAG

Open 3 terminals in the project folder. Run one command in each and leave all of them open.

**1. AI model** (wait for "Model ready on port 9000")

    ~/studyrag-venv/bin/python bridge/server.py

**2. C++ server** (wait for "studyrag_server on port 8080")

    cmake -S . -B build && cmake --build build -j2 && ./build/studyrag_server data 8080

**3. Website**

    python3 -m http.server 5500 --directory frontend

Then open http://localhost:5500 in your browser. Press Ctrl+C in each terminal to stop.

## First time on a new computer

You need git, CMake, a C++17 compiler, Python 3 and curl. Install the AI model's packages once:

    python3 -m venv --without-pip ~/studyrag-venv
    curl -fsSL https://bootstrap.pypa.io/get-pip.py -o /tmp/get-pip.py
    ~/studyrag-venv/bin/python /tmp/get-pip.py
    ~/studyrag-venv/bin/pip install torch --index-url https://download.pytorch.org/whl/cpu
    ~/studyrag-venv/bin/pip install transformers

The first start of the AI model also downloads Qwen (about 1 GB).
If your packages are in a .venv folder inside the project, use .venv/bin/python in command 1.

## Good to know

- Without the AI model, only the Ask page stops giving answers. The rest still works.
- Accounts, rooms and notes are saved in data/ on the computer that runs the C++ server.
- "Address already in use" means it is probably already running in another terminal.
