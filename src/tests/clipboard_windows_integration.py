"""Opt-in desktop verification of np's Windows clipboard writes."""

import argparse
from contextlib import contextmanager
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid

from console_integration import checked, run_conpty, terminal_lines

CF_UNICODETEXT = 13
GMEM_MOVEABLE = 0x0002
WS_POPUP = 0x80000000
WARN_OPEN = b"np: warning: result was not copied: could not open clipboard\n"
REJECT_FIRST = b"np: error: operand 1: empty path\n"
REJECT_SECOND = b"np: error: operand 2: empty path\n"
WORKER_FAILURES = {
    10: "invalid worker arguments",
    11: "could not set UTF-8 console code pages",
    12: "could not open CONOUT$",
    13: "could not create a child stdin pipe",
    14: "could not open child stdin",
    15: "could not create a child stderr pipe",
    16: "could not create a kill-on-close job",
    17: "could not create the child process in its job",
    19: "could not cancel the blocked child read",
    20: "child did not exit before timeout",
    21: "could not save the child status and stderr",
}


def bind(api, name, result, *args):
    function = getattr(api, name)
    function.restype = result
    function.argtypes = args


def require_equal(case, actual, expected):
    if actual != expected:
        raise RuntimeError(f"{case}: actual={ascii(actual)}, expected={ascii(expected)}")


class Clipboard:
    """Independent CF_UNICODETEXT setup/readback for desktop checks."""

    def __init__(self):
        self.user = user = ctypes.WinDLL("user32", use_last_error=True)
        self.kernel = kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        handle = wintypes.HANDLE
        string = wintypes.LPCWSTR
        bind(user, "CreateWindowExW", handle, wintypes.DWORD, string, string,
             wintypes.DWORD, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
             handle, handle, handle, ctypes.c_void_p)
        bind(user, "DestroyWindow", wintypes.BOOL, handle)
        bind(user, "OpenClipboard", wintypes.BOOL, handle)
        bind(user, "CloseClipboard", wintypes.BOOL)
        bind(user, "EmptyClipboard", wintypes.BOOL)
        bind(user, "SetClipboardData", handle, wintypes.UINT, handle)
        bind(user, "GetClipboardData", handle, wintypes.UINT)
        bind(user, "EnumClipboardFormats", wintypes.UINT, wintypes.UINT)
        bind(kernel, "GetModuleHandleW", handle, string)
        bind(kernel, "GlobalAlloc", handle, wintypes.UINT, ctypes.c_size_t)
        bind(kernel, "GlobalFree", handle, handle)
        bind(kernel, "GlobalLock", ctypes.c_void_p, handle)
        bind(kernel, "GlobalUnlock", wintypes.BOOL, handle)
        bind(kernel, "GlobalSize", ctypes.c_size_t, handle)

    @contextmanager
    def opened(self, owner=None):
        for attempt in range(15):
            if self.user.OpenClipboard(owner):
                break
            if attempt == 14:
                checked(False, "OpenClipboard in desktop harness")
            time.sleep(0.01)
        try:
            yield
        finally:
            checked(self.user.CloseClipboard(), "CloseClipboard in desktop harness")

    @contextmanager
    def locked(self, storage):
        pointer = self.kernel.GlobalLock(storage)
        checked(pointer, "GlobalLock in desktop harness")
        try:
            yield pointer
        finally:
            if not self.kernel.GlobalUnlock(storage):
                checked(ctypes.get_last_error() == 0, "GlobalUnlock in desktop harness")

    def write_text(self, text):
        owner = self.user.CreateWindowExW(0, "STATIC", None, WS_POPUP, 0, 0, 0, 0,
                                         None, None, self.kernel.GetModuleHandleW(None), None)
        checked(owner, "CreateWindowExW in desktop harness")
        storage = None
        try:
            payload = text.encode("utf-16-le") + b"\0\0"
            storage = self.kernel.GlobalAlloc(GMEM_MOVEABLE, len(payload))
            checked(storage, "GlobalAlloc in desktop harness")
            with self.locked(storage) as pointer:
                ctypes.memmove(pointer, payload, len(payload))
            with self.opened(owner):
                checked(self.user.EmptyClipboard(), "EmptyClipboard in desktop harness")
                checked(self.user.SetClipboardData(CF_UNICODETEXT, storage),
                        "SetClipboardData in desktop harness")
                storage = None
        finally:
            if storage:
                self.kernel.GlobalFree(storage)
            self.user.DestroyWindow(owner)

    def read_text(self):
        with self.opened():
            # Windows can synthesize CF_UNICODETEXT from CF_TEXT.  The format
            # published by np must precede synthesized formats in enumeration.
            require_equal("first native clipboard format", self.user.EnumClipboardFormats(0),
                          CF_UNICODETEXT)
            storage = self.user.GetClipboardData(CF_UNICODETEXT)
            checked(storage, "GetClipboardData(CF_UNICODETEXT) in desktop harness")
            size = self.kernel.GlobalSize(storage)
            checked(size, "GlobalSize in desktop harness")
            with self.locked(storage) as pointer:
                raw = ctypes.string_at(pointer, size)
        for index in range(0, len(raw) - 1, 2):
            if raw[index:index + 2] == b"\0\0":
                return raw[:index].decode("utf-16-le")
        raise RuntimeError("CF_UNICODETEXT data did not contain a UTF-16 NUL terminator")


def product_environment(copy=None):
    env = {name: value for name, value in os.environ.items()
           if name.upper() != "NP_COPY_TO_CLIPBOARD"}
    if copy is not None:
        env["NP_COPY_TO_CLIPBOARD"] = copy
    return env


def invoke_terminal(case, directory, worker, exe, operands, *, copy=None,
                    stdin="console", data=b""):
    input_path = directory / "stdin"
    result_path = directory / "result"
    cancel_path = directory / "cancel"
    input_path.write_bytes(data)
    for path in (result_path, cancel_path):
        if path.exists():
            path.unlink()
    child_args = subprocess.list2cmdline([str(exe), *operands])
    arguments = [str(worker), str(exe), child_args, stdin,
                 str(input_path), str(result_path), str(cancel_path)]

    def cancel_read(_send):
        cancel_path.touch()

    status, output = run_conpty(arguments, cwd=directory, env=product_environment(copy),
                                trigger=b"first" if stdin == "abort" else None,
                                on_trigger=cancel_read if stdin == "abort" else None,
                                timeout_ms=8500 if stdin == "abort" else 6500)
    if status:
        raise RuntimeError(f"{case}: worker exit {status}: "
                           f"{WORKER_FAILURES.get(status, 'unknown error')}; {output!r}")
    code, separator, stderr = result_path.read_bytes().partition(b"\n")
    if not separator or not code.isdigit():
        raise RuntimeError(f"{case}: invalid worker result record {code!r}")
    return int(code), terminal_lines(output), stderr


def run(exe, worker):
    clipboard = Clipboard()
    run_id = uuid.uuid4().hex

    def seed(case):
        sentinel = f"np-{run_id}-{case}"
        clipboard.write_text(sentinel)
        return sentinel

    def check_clipboard(case, expected):
        require_equal(f"{case} clipboard", clipboard.read_text(), expected)

    with tempfile.TemporaryDirectory(prefix="np-clipboard-") as name:
        directory = Path(name)

        def terminal(case, operands, **options):
            return invoke_terminal(case, directory, worker, exe, operands, **options)

        sentinel = seed("exact-zero")
        operand = "café/emoji 😀"
        quoted = '"café\\emoji 😀"'
        disabled = terminal("exact-zero", [operand], copy="0")
        require_equal("exact-zero process", disabled, (0, [quoted], b""))
        check_clipboard("exact-zero", sentinel)

        seed("single")
        require_equal("enabled process", terminal("single", [operand]), disabled)
        check_clipboard("single", quoted)

        seed("multiple-mixed")
        result = terminal("multiple-mixed", ["first", "", "-", "last"], copy="false",
                          stdin="file", data=(operand + "\r\n").encode("utf-8"))
        require_equal("multiple-mixed process", result,
                      (1, ["first", quoted, "last"], REJECT_SECOND))
        check_clipboard("multiple-mixed", "\r\n".join(["first", quoted, "last"]))

        sentinel = seed("pipe-output")
        result = subprocess.run([str(exe), "first"], cwd=directory, input=b"",
                                capture_output=True, env=product_environment(), timeout=6)
        require_equal("pipe-output process", (result.returncode, result.stdout, result.stderr),
                      (0, b"first\n", b""))
        check_clipboard("pipe-output", sentinel)

        sentinel = seed("file-output")
        output_path = directory / "stdout"
        with output_path.open("wb") as output:
            result = subprocess.run([str(exe), "first"], cwd=directory, input=b"", stdout=output,
                                    stderr=subprocess.PIPE, env=product_environment(), timeout=6)
        require_equal("file-output process",
                      (result.returncode, output_path.read_bytes(), result.stderr),
                      (0, b"first\n", b""))
        check_clipboard("file-output", sentinel)

        for case, operands, status, error, prefix in (
                ("bare", [], 0, b"", "np - Path Normalizer for Windows"),
                ("help", ["--help"], 0, b"", "np - Path Normalizer for Windows"),
                ("version", ["--version"], 0, b"", "np "),
                ("marker", ["--"], 2, b"np: error: No path provided; see --help\n", ""),
                ("option", ["first", "--unknown"], 2,
                 b"np: error: Unknown option; see --help\n", ""),
                ("empty-stdin", ["-"], 0, b"", ""),
                ("rejected", [""], 1, REJECT_FIRST, "")):
            sentinel = seed(case)
            code, lines, stderr = terminal(case, operands,
                                           stdin="pipe" if case == "empty-stdin" else "console")
            require_equal(f"{case} status and stderr", (code, stderr), (status, error))
            if prefix:
                if not lines or not lines[0].startswith(prefix):
                    raise RuntimeError(f"{case}: unexpected information output {ascii(lines)}")
            else:
                require_equal(f"{case} output", lines, [])
            check_clipboard(case, sentinel)

        sentinel = seed("aborted-read")
        require_equal("aborted-read process", terminal("aborted-read", ["first", "-"], stdin="abort"),
                      (2, ["first"], b"np: error: standard input read failed\n"))
        check_clipboard("aborted-read", sentinel)

        for case, operands, status, prior_error in (
                ("contention-success", ["first"], 0, b""),
                ("contention-mixed", ["first", ""], 1, REJECT_SECOND)):
            sentinel = seed(case)
            with clipboard.opened():
                require_equal(f"{case} process", terminal(case, operands),
                              (status, ["first"], prior_error + WARN_OPEN))
            check_clipboard(case, sentinel)

    print("Windows CF_UNICODETEXT, ConPTY, redirection, read cancellation, and contention passed")


def main():
    if os.environ.get("NP_TEST_REAL_CLIPBOARD") != "1":
        print("Set NP_TEST_REAL_CLIPBOARD=1 to run the desktop clipboard test")
        return 77
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--worker", required=True, type=Path)
    args = parser.parse_args()
    try:
        if os.name != "nt":
            raise RuntimeError("a Windows desktop session is required")
        run(args.exe.resolve(strict=True), args.worker.resolve(strict=True))
    except Exception as error:
        print(f"clipboard integration failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
