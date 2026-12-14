#!/usr/bin/env python3
"""Test actual menu resource lifecycles on the host; no device or radio access.

Requires Python 3.9+ and GCC/Clang with C++17 and threading support. MSVC cl is
also supported from a Visual Studio developer shell. Generated source fragments
and executables live only in a temporary directory, not in the checkout.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "menu_memory"
SOURCES = (
    "src/modules/ble/ble_spam.cpp",
    "src/modules/ble/BLE_Suite.cpp",
    "src/core/display.cpp",
    "src/core/utils.cpp",
    "src/core/utils.h",
    "include/globals.h",
)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def unique_index(source, marker):
    if source.count(marker) != 1:
        raise ValueError("Source boundary is missing or ambiguous: " + marker)
    return source.index(marker)


def block(source, marker):
    """Return the complete actual definition, respecting comments and literals."""
    start = unique_index(source, marker)
    opening = source.index("{", start)
    depth, mode, index = 0, "code", opening
    while index < len(source):
        char = source[index]
        following = source[index + 1] if index + 1 < len(source) else ""
        if mode == "line":
            if char == "\n":
                mode = "code"
        elif mode == "comment":
            if char == "*" and following == "/":
                mode = "code"
                index += 1
        elif mode in ("string", "char"):
            if char == "\\":
                index += 1
            elif char == ('"' if mode == "string" else "'"):
                mode = "code"
        elif char == "/" and following == "/":
            mode = "line"
            index += 1
        elif char == "/" and following == "*":
            mode = "comment"
            index += 1
        elif char == '"':
            mode = "string"
        elif char == "'":
            mode = "char"
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
        index += 1
    raise ValueError("Unclosed source definition: " + marker)


def region(source, start, end):
    begin, finish = unique_index(source, start), unique_index(source, end)
    if finish <= begin:
        raise ValueError("Reversed source boundaries")
    return source[begin:finish]


def replace_once(source, old, new):
    unique_index(source, old)
    return source.replace(old, new, 1)


def extract_sources():
    raw = {name: (ROOT / name).read_bytes() for name in SOURCES}
    text = {name: data.decode("utf-8").replace("\r\n", "\n") for name, data in raw.items()}
    spam = block(text[SOURCES[0]], "void spamMenu()")
    suite = block(text[SOURCES[1]], "void BleSuiteMenu()")
    option = block(text["include/globals.h"], "struct Option {") + ";\n"
    dispatch_matches = re.findall(
        r"auto operation = options\[chosen\]\.operation;\s+"
        r"remoteMenu\.suspend\(\);\s+if \(operation\) operation\(\);",
        text["src/core/display.cpp"],
    )
    if len(dispatch_matches) != 1:
        raise ValueError("Review the changed callback dispatch before updating this extraction")
    release = "std::vector<Option>().swap(options);"
    # These variants intentionally restore each ownership defect independently.
    # There is no dependency on a previous Git checkout or copied implementation.
    old_spam = replace_once(spam, release, "")
    old_suite = replace_once(suite, release, "")
    header = block(text["src/core/utils.h"], "class RemoteMenuScope {") + ";\n"
    scope = region(text["src/core/utils.cpp"], "struct RemoteMenuScope::State {", "String getOptionsJSON()")
    suspend = block(scope, "void RemoteMenuScope::suspend()")
    old_suspend = replace_once(suspend, "delete _state;", "")
    old_suspend = replace_once(old_suspend, "_state = nullptr;", "if (_state) _state->requested = -1;")
    old_scope = replace_once(scope, suspend, old_suspend)
    destructor = block(old_scope, "RemoteMenuScope::~RemoteMenuScope()")
    old_destructor = replace_once(destructor, "suspend();", "suspend();\n    delete _state;")
    old_scope = replace_once(old_scope, destructor, old_destructor)
    fragments = {
        "option.inc": option,
        "dispatch.inc": dispatch_matches[0],
        "entries.inc": spam + "\n\n" + suite + "\n",
        "old-spam.inc": old_spam + "\n\n" + suite + "\n",
        "old-suite.inc": spam + "\n\n" + old_suite + "\n",
        "scope.h": header,
        "candidate.inc": scope,
        "baseline.inc": old_scope,
    }
    provenance = {
        "source_sha256": {name: digest(data) for name, data in raw.items()},
        "extracted_sha256": {name: digest(data.encode("utf-8")) for name, data in fragments.items()},
        "fixture_sha256": {name: digest((FIXTURES / name).read_bytes()) for name in ("ble_entry.cpp", "remote_scope.cpp")},
    }
    return fragments, provenance


def compiler_command(compiler, source, output, macro, asan):
    is_msvc = Path(compiler).stem.lower() in ("cl", "clang-cl")
    if is_msvc:
        flags = ["/nologo", "/std:c++17", "/EHsc", "/Od", "/utf-8", "/W4"]
        if asan:
            flags += ["/Zi", "/fsanitize=address"]
        if macro:
            flags += ["/D" + macro]
        return [compiler] + flags + ["/Fe:" + str(output), "/Fo:" + str(output.with_suffix(".obj")), str(source)]
    flags = ["-std=c++17", "-pthread", "-O1", "-g", "-Wall", "-Wextra", "-Wpedantic"]
    if asan:
        flags += ["-fsanitize=address", "-fno-omit-frame-pointer"]
    if macro:
        flags += ["-D" + macro]
    return [compiler] + flags + [str(source), "-o", str(output)]


def compile_and_run(compiler, directory, name, fixture, macro, asan, regression=False):
    executable = directory / (name + (".exe" if os.name == "nt" else ""))
    command = compiler_command(compiler, directory / fixture, executable, macro, asan)
    built = subprocess.run(command, cwd=directory, capture_output=True, text=True, errors="replace", timeout=120)
    if built.returncode:
        raise RuntimeError("Compilation failed for " + name + "\n" + built.stdout + built.stderr)
    executed = subprocess.run([str(executable)], cwd=directory, capture_output=True, text=True, errors="replace", timeout=90)
    try:
        result = json.loads(executed.stdout.strip())
    except ValueError as error:
        raise RuntimeError("Test did not produce its result: " + name + "\n" + executed.stdout + executed.stderr) from error
    if any(term in executed.stderr for term in ("AddressSanitizer", "LeakSanitizer", "runtime error:")):
        raise RuntimeError("Sanitizer failure in " + name + "\n" + executed.stderr)
    checks, failures = result.get("checks"), result.get("failures")
    if not isinstance(checks, int) or checks <= 0 or not isinstance(failures, int):
        raise RuntimeError("Invalid test counts: " + name)
    if regression:
        if executed.returncode != 1 or failures <= 0 or "FAIL " not in executed.stderr:
            raise RuntimeError("The restored ownership defect was not detected: " + name)
    elif executed.returncode != 0 or failures != 0:
        raise RuntimeError("Lifecycle test failed: " + name + "\n" + executed.stderr)
    return {"name": name, "checks": checks, "failures": failures, "expected_regression": regression}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default=os.environ.get("CXX"), help="C++ compiler executable (default: CXX, g++, clang++, or cl)")
    parser.add_argument("--asan", action="store_true", help="Compile and execute with AddressSanitizer")
    parser.add_argument("--output", type=Path, help="Optionally save the JSON result outside generated temporary files")
    args = parser.parse_args()
    compiler = args.cxx or next((value for name in ("g++", "clang++", "cl") if (value := shutil.which(name))), None)
    if not compiler:
        parser.error("No C++ compiler found; install GCC/Clang or use a Visual Studio developer shell")
    fragments, provenance = extract_sources()
    with tempfile.TemporaryDirectory(prefix="nmk-menu-memory-") as temporary:
        directory = Path(temporary)
        for name, source in fragments.items():
            (directory / name).write_text(source, encoding="utf-8")
        for fixture in ("ble_entry.cpp", "remote_scope.cpp"):
            shutil.copyfile(FIXTURES / fixture, directory / fixture)
        cases = [
            ("ble_entry", "ble_entry.cpp", None, False),
            ("remote_scope", "remote_scope.cpp", None, False),
            ("restore_spam_menu_retention", "ble_entry.cpp", "OLD_SPAM", True),
            ("restore_suite_menu_retention", "ble_entry.cpp", "OLD_SUITE", True),
            ("restore_remote_snapshot_retention", "remote_scope.cpp", "BASELINE", True),
        ]
        results = [compile_and_run(compiler, directory, name, fixture, macro, args.asan, regression) for name, fixture, macro, regression in cases]
    # Prevent accepting results against source or test bytes that changed mid-run.
    for name, expected in provenance["source_sha256"].items():
        if digest((ROOT / name).read_bytes()) != expected:
            raise RuntimeError("Source changed during tests: " + name)
    for name, expected in provenance["fixture_sha256"].items():
        if digest((FIXTURES / name).read_bytes()) != expected:
            raise RuntimeError("Test fixture changed during tests: " + name)
    report = {
        "passed": True,
        "asan": args.asan,
        "compiler": Path(compiler).name,
        "candidate_checks": sum(item["checks"] for item in results if not item["expected_regression"]),
        "candidate_failures": 0,
        "cases": results,
        "provenance": provenance,
        "scope": "Actual extracted menu lifecycles with host substitutes; no device, BLE, network, SD or screen operations",
        "limitations": "Does not measure ESP32 DMA or validate hardware. Thread scheduling can change the concurrent assertion count.",
    }
    rendered = json.dumps(report, indent=2)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(rendered + "\n", encoding="utf-8")
    print(rendered)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
        print("Menu memory tests failed: " + str(error), file=sys.stderr)
        raise SystemExit(1)
