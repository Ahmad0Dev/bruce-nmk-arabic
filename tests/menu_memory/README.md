# Menu memory lifecycle tests

Run from the repository root with Python 3.9+ and a C++17 compiler:

```sh
python tools/test_menu_memory.py
```

Linux CI, with GCC or Clang and AddressSanitizer:

```sh
python tools/test_menu_memory.py --asan
```

Use `--cxx clang++` to choose a compiler, or `--cxx cl` from a Visual Studio developer shell on Windows. `--output result.json` optionally saves the same JSON written to stdout. Compiled executables and generated includes are created in a temporary directory and removed after the run.

The runner extracts the complete current `spamMenu`, `BleSuiteMenu`, `RemoteMenuScope` implementation, `Option` declaration, and callback dispatch from `src/` and `include/`. The fixtures include these generated fragments; they do not carry a separate implementation of the firmware functions. Extraction fails if its boundaries or ownership transitions change and require review. Source, fixture, and extracted fragment hashes are included in the result, and the source is checked again after execution.

The tests cover release before tool entry, lifetime of a currently executing callback, nested menus, repeated suspension, disabled selections, a reader holding the lock during release, and concurrent readers and selections. Three independent mutation controls restore the obsolete parent menu or remote snapshot retention; each must fail the ownership checks. They do not require Git history, private reports, a board, or a serial connection.

The host replaces Arduino strings and FreeRTOS mutexes with C++ equivalents. Radio operations and interactive list choices are inert substitutes. Passing checks establish ownership and lifetime behavior; they do **not** measure ESP32 DMA availability or claim physical tool acceptance. The number of checks in the concurrent group can vary with thread scheduling.
