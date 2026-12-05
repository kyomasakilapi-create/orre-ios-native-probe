"""Build and run the asset-free Probe Windows x64 runtime checks."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys

from build_extra_probe import build_probe
from build_guest_probe import build


NATIVE = Path(__file__).resolve().parents[1]
CORE = NATIVE / "core"
TESTS = NATIVE / "tests"
PROBES = NATIVE / "probes"
TARGET = "x86_64-w64-windows-gnu"


def verify_executable(path):
    data = path.read_bytes()
    if data[:2] != b"MZ":
        raise ValueError(f"Win64 PE executable expected: {path.name}")
    at, = struct.unpack_from("<I", data, 0x3C)
    if data[at:at + 6] != b"PE\0\0\x64\x86" or struct.unpack_from("<H", data, at + 24)[0] != 0x20B:
        raise ValueError(f"Win64 x64 PE executable expected: {path.name}")


def build_checks(clang, cc, port, output):
    output.mkdir(parents=True, exist_ok=True)
    basic = output / "guest-probe.o"
    build(clang, port, PROBES / "guest_probe.c", basic, TARGET)
    worker, _, _ = build_probe(clang, port, output / "worker-probe", TARGET, NATIVE,
                               PROBES / "thread_probe.c", "thread_probe")
    scheduler, registry, _ = build_probe(clang, port, output / "scheduler-probe", TARGET, NATIVE,
                                         PROBES / "os_threads_probe.c", "os_threads_probe",
                                         registry_name="orre_threads_extra")
    video, video_registry, _ = build_probe(clang, port, output / "video-probe", TARGET, NATIVE,
                                           PROBES / "video_probe.c", "video_probe",
                                           registry_name="orre_video_extra")
    variadic, variadic_registry, _ = build_probe(clang, port, output / "variadic-probe", TARGET, NATIVE,
                                               PROBES / "variadic_probe.c", "variadic_probe", allow_variadic=True,
                                               registry_name="orre_variadic_extra")

    def core_sources(*names):
        return [CORE / (name + ".c") for name in names]

    memory = core_sources("guest_window", "guest_access")
    stack = [*core_sources("guest_stack"), CORE / "guest_stack_win64.S"]
    worker_core = core_sources("thread_stack", "native_thread")
    runtime = core_sources("runtime_core", "function_dispatch", "extra_image")
    os = core_sources("host_clock", "os_context", "os_threads")
    checks = (
        ("guest-stack", (), [*memory, *stack, basic, TESTS / "windows_guest_stack_runner.c"]),
        ("stack-abi", (), [*memory, *stack, *worker_core, TESTS / "win64_stack_runner.c"]),
        ("native-worker", ("ORRE_THREAD_TEST_STANDALONE", "ORRE_CONVERTED_THREAD_PROBE"),
         [*memory, *stack, *worker_core, worker, TESTS / "thread_stacks_runner.c"]),
        ("os-scheduler", ("ORRE_OS_THREADS_TEST_STANDALONE", "ORRE_CONVERTED_OS_THREADS_PROBE"),
         [*memory, *stack, *worker_core, *runtime, *os, scheduler, registry, TESTS / "os_threads_runner.c"]),
        ("vi-retrace", ("ORRE_VIDEO_TEST_STANDALONE", "ORRE_CONVERTED_VIDEO_PROBE"),
         [*memory, *stack, *worker_core, *runtime, *os, *core_sources("video", "xfb"),
          video, video_registry, TESTS / "video_runner.c"]),
        ("wide-variadic", ("ORRE_STACK_TEST_STANDALONE", "ORRE_TEST_WIN64_VARIADIC"),
         [*memory, *stack, *core_sources("extra_image"), variadic, variadic_registry, TESTS / "guest_stack_runner.c"]),
        ("gs-coroutine", (), [*memory, *stack, *runtime, *core_sources("xd_gs_threads"), CORE / "xd_gs_context_win64.S",
                             TESTS / "gs_threads_runner.c"]),
    )
    executables = []
    for name, defines, sources in checks:
        exe = output / (name + ".exe")
        subprocess.run([*cc, "-std=c11", "-O2", "-UNDEBUG",
                        "-Wall", "-Wextra", "-Werror", "-DORRE_RUNTIME_BUILD", "-DORRE_WINDOWS_RUNTIME",
                        "-U_WIN32_WINNT", "-D_WIN32_WINNT=0x0A00",
                        "-I" + str(CORE), *("-D" + define for define in defines), *sources, "-o", exe],
                       check=True, timeout=120)
        verify_executable(exe)
        executables.append(exe)
    return executables


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang", required=True, help="LLVM-MinGW clang.exe or compatible clang driver")
    parser.add_argument("--cc", help="optional host compiler driver already configured for Win64 GNU")
    parser.add_argument("--port", required=True, type=Path, help="pinned port checkout supplying tools/befix.py")
    parser.add_argument("--output", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compile-only", action="store_true", help="inspect Win64 PE build without executing it")
    mode.add_argument("--runner", type=Path, help="optional Windows executable runner for a non-Windows test host")
    args = parser.parse_args()
    if not (args.compile_only or args.runner or sys.platform == "win32"):
        parser.error("this host requires --compile-only or --runner")
    output = args.output.resolve()
    cc = [args.cc] if args.cc else [args.clang, "--no-default-config", f"--target={TARGET}"]
    checks = build_checks(args.clang, cc, args.port.resolve(), output)
    results = []
    successful = True
    for exe in checks:
        if args.compile_only:
            results.append({"check": exe.stem, "state": "cross-linked"})
            continue
        command = [args.runner.resolve(), exe] if args.runner else [exe]
        try:
            result = subprocess.run(command, timeout=30, capture_output=True, text=True, encoding="utf-8", errors="replace")
        except subprocess.TimeoutExpired:
            results.append({"check": exe.stem, "state": "timeout"})
            successful = False
            continue
        if result.stdout.strip():
            print(result.stdout.strip())
        if result.returncode and result.stderr.strip():
            print(result.stderr.strip(), file=sys.stderr)
        results.append({"check": exe.stem, "state": "passed" if result.returncode == 0 else "failed",
                        "exit_code": result.returncode})
        successful = successful and result.returncode == 0
    report = {"target": TARGET, "disc_input": False, "runner": bool(args.runner), "checks": results}
    (output / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if successful else 1


if __name__ == "__main__":
    sys.exit(main())
