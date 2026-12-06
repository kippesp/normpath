"""Bounded real-descriptor, terminal and substituted-boundary failure checks."""

import argparse
from contextlib import contextmanager
import os
from pathlib import Path
import pty
import select
import subprocess
import tempfile
import termios
import time
import unittest

from macos_cli_tests import closed_pipe, default_sigpipe, diagnostic


PRODUCT = None
STARTUP_DRIVER = None
UNEXPECTED_DRIVER = None


@contextmanager
def child_process(executable, operands, **streams):
    child = subprocess.Popen([str(executable), *operands],
                             preexec_fn=default_sigpipe, **streams)
    original_error = None
    try:
        yield child
    except BaseException as error:
        original_error = error
        raise
    finally:
        try:
            try:
                if child.poll() is None:
                    child.kill()
                child.wait(timeout=5)
            finally:
                for stream in (child.stdin, child.stdout, child.stderr):
                    if stream is not None:
                        stream.close()
        except Exception as cleanup_error:
            if original_error is not None:
                # Keep the test failure primary, with cleanup failure as context.
                raise original_error from cleanup_error
            raise


def read_exact(descriptor, count):
    result = b""
    deadline = time.monotonic() + 5
    while len(result) < count:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([descriptor], [], [], remaining)[0]:
            raise AssertionError(f"output timed out after {result!r}")
        part = os.read(descriptor, count - len(result))
        if not part:
            raise AssertionError(f"unexpected EOF after {result!r}")
        result += part
    return result


@contextmanager
def terminal():
    master, slave = pty.openpty()
    try:
        attributes = termios.tcgetattr(slave)
        attributes[0] &= ~(termios.ISTRIP | termios.INLCR | termios.IGNCR)
        attributes[1] &= ~termios.OPOST
        attributes[3] |= termios.ICANON
        # Keep canonical input/EOF, suppress echo, and let received Ctrl+Z be
        # content instead of the terminal's suspend command.
        attributes[3] &= ~(termios.ECHO | termios.ECHONL | termios.ISIG)
        attributes[6][termios.VEOF] = b"\x04"
        termios.tcsetattr(slave, termios.TCSANOW, attributes)
        yield master, slave
    finally:
        os.close(master)
        os.close(slave)


class MacStreamTests(unittest.TestCase):
    def test_mid_record_stdout_failure(self):
        # A file avoids feeding stdin while the child is blocked on stdout.
        # This record exceeds Darwin pipe capacity; read one prefix, then close.
        with tempfile.TemporaryFile() as source:
            source.write(b"file:///tmp/%FF\n" + b"x" * (8 * 1024 * 1024) + b"\nlater\n")
            source.seek(0)
            with child_process(PRODUCT, ["-", "after"], stdin=source,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
                self.assertEqual(read_exact(child.stdout.fileno(), 4096), b"x" * 4096)
                self.assertIsNone(child.poll(), "large record did not block on delivery")
                child.stdout.close()
                child.wait(timeout=5)
                self.assertEqual(child.returncode, 2)
                self.assertRegex(
                    child.stderr.read(),
                    rb"\Anp: error: stdin line 1: local URL decodes to invalid UTF-8\n"
                    rb"np: error: standard stream (write|flush) failed\n\Z")

    def test_nonblocking_read_failure_discards_partial_record(self):
        # Keep a writer open with no more bytes. A real nonblocking read gets
        # EAGAIN rather than EOF after consuming the supplied partial record.
        for data, output, prior in (
                (b"", b"", b""),
                (b"first\npartial", b"first\n", b""),
                (b"file:///tmp/%FF\npartial", b"",
                 diagnostic("stdin line 1", "local URL decodes to invalid UTF-8"))):
            with self.subTest(data=data):
                read, write = os.pipe()
                try:
                    os.set_blocking(read, False)
                    if data:
                        self.assertEqual(os.write(write, data), len(data))
                    with child_process(PRODUCT, ["-", "later", "-"], stdin=read,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
                        output_bytes, error = child.communicate(timeout=5)
                        self.assertEqual((child.returncode, output_bytes, error),
                                         (2, output, prior + b"np: error: standard input read failed\n"))
                finally:
                    os.close(read)
                    os.close(write)

    def test_terminal_unicode_rejection_ctrl_z_and_sticky_eof(self):
        with terminal() as (master, slave):
            with child_process(PRODUCT, ["-", "after", "-", "last"],
                               stdin=slave, stdout=slave, stderr=slave) as child:
                data = "café/漢字\n".encode() + b"file:///tmp/%FF\n\x1a\n"
                self.assertEqual(os.write(master, data), len(data))
                expected = ("'café/漢字'\n".encode() +
                            diagnostic("stdin line 2", "local URL decodes to invalid UTF-8") +
                            b"'\x1a'\n")
                self.assertEqual(read_exact(master, len(expected)), expected)
                os.write(master, b"\x04")  # Canonical EOF at an empty line.
                self.assertEqual(read_exact(master, len(b"after\nlast\n")), b"after\nlast\n")
                # The master stays open: a second stdin read would block.
                self.assertEqual(child.wait(timeout=5), 1)
                self.assertFalse(select.select([master], [], [], 0)[0], "unexpected terminal output")

    def test_terminal_unterminated_final_record(self):
        with terminal() as (master, slave):
            with child_process(PRODUCT, ["-", "after", "-"], stdin=slave,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
                os.write(master, b"first\n")
                self.assertEqual(read_exact(child.stdout.fileno(), 6), b"first\n")
                # First Ctrl+D delivers pending bytes; the next produces EOF.
                os.write(master, "fin/é".encode() + b"\x04\x04")
                output, error = child.communicate(timeout=5)
                self.assertEqual((child.returncode, output, error),
                                 (0, "'fin/é'\nafter\n".encode(), b""))

    def test_failed_startup_never_enters_application_or_reads_stdin(self):
        with child_process(STARTUP_DRIVER, ["--help", "-"], stdin=subprocess.PIPE,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
            self.assertEqual(child.wait(timeout=5), 2)
            self.assertEqual((child.stdout.read(), child.stderr.read()), (b"", b""))

    def test_unexpected_failure_preserves_output_and_stops(self):
        for operands, prior in ((["first", "throw", "later", "-"], b""),
                                (["first", "reject", "throw", "later", "-"],
                                 diagnostic("operand 2", "test rejection"))):
            with self.subTest(operands=operands):
                with child_process(UNEXPECTED_DRIVER, operands, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
                    self.assertEqual(child.wait(timeout=5), 2)
                    self.assertEqual((child.stdout.read(), child.stderr.read()),
                                     (b"first\n", prior + b"np: error: unexpected failure\n"))

    def test_unexpected_failure_with_failed_stderr_is_terminal(self):
        write = closed_pipe()
        try:
            with child_process(UNEXPECTED_DRIVER, ["first", "throw", "later", "-"],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=write) as child:
                self.assertEqual(child.wait(timeout=5), 2)
                self.assertEqual(child.stdout.read(), b"first\n")
        finally:
            os.close(write)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--product", type=Path, required=True)
    parser.add_argument("--startup-driver", type=Path, required=True)
    parser.add_argument("--unexpected-driver", type=Path, required=True)
    arguments = parser.parse_args()
    PRODUCT = arguments.product.resolve()
    STARTUP_DRIVER = arguments.startup_driver.resolve()
    UNEXPECTED_DRIVER = arguments.unexpected_driver.resolve()
    unittest.main(argv=[__file__])
