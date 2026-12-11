"""Opt-in checks of the product's terminal and general pasteboard behavior."""

import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import unittest
import uuid

from macos_cli_tests import HELP, diagnostic
from macos_stream_integration import child_process, terminal


PRODUCT = None
READBACK = None
OPT_OUT = "NP_COPY_TO_CLIPBOARD"


def product_environment(setting, **overrides):
    environment = os.environ.copy()
    environment.pop(OPT_OUT, None)
    if setting is not None:
        environment[OPT_OUT] = setting
    environment.update(overrides)
    return environment


def run_terminal(operands, source, environment):
    with terminal() as (master, slave):
        with child_process(PRODUCT, operands, stdin=source, stdout=slave,
                           stderr=subprocess.PIPE, env=environment) as child:
            _, error = child.communicate(timeout=5)
            # The child has exited and the slave remains open. Read only queued
            # bytes, without relying on a platform-specific terminal EOF.
            output = bytearray()
            while select.select([master], [], [], 0)[0]:
                output.extend(os.read(master, 4096))
            return child.returncode, bytes(output), error


def run_with_file_input(operands, data=b"", setting=None, **overrides):
    with tempfile.TemporaryFile() as source:
        source.write(data)
        source.seek(0)
        return run_terminal(operands, source, product_environment(setting, **overrides))


class MacClipboardTests(unittest.TestCase):
    def readback(self):
        result = subprocess.run([str(READBACK)], capture_output=True, check=False, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, b"")
        return result.stdout

    def seed(self):
        sentinel = ("np-clipboard-sentinel-" + uuid.uuid4().hex).encode("ascii")
        subprocess.run(["/usr/bin/pbcopy"], input=sentinel, capture_output=True,
                       env={**os.environ, "LC_ALL": "C"}, check=True, timeout=5)
        self.assertEqual(self.readback(), sentinel)
        return sentinel

    def test_terminal_text_and_exact_opt_out(self):
        cases = (
            ("single result", ["file:///tmp/My%20File"], b"", b"'/tmp/My File'\n"),
            ("Unicode, quoting, stdin, and embedded LF",
             ["first", "-", "file:///tmp/a%0Ab", "O'Brien 😀"], "café/漢字\n".encode(),
             "first\n'café/漢字'\n'/tmp/a\nb'\n'O'\\''Brien 😀'\n".encode()),
        )
        for label, operands, data, output in cases:
            with self.subTest(case=label):
                self.seed()
                enabled = run_with_file_input(operands, data)
                self.assertEqual(enabled, (0, output, b""))
                self.assertEqual(self.readback(), output[:-1])

                sentinel = self.seed()
                disabled = run_with_file_input(operands, data, setting="0")
                self.assertEqual(disabled, enabled)
                self.assertEqual(self.readback(), sentinel)

    def test_nonzero_setting_and_ssh_environment_do_not_disable(self):
        self.seed()
        result = run_with_file_input(["first"], setting="false",
                                     SSH_CONNECTION="192.0.2.1 12345 192.0.2.2 22",
                                     SSH_TTY="/dev/tty-fixture")
        self.assertEqual(result, (0, b"first\n", b""))
        self.assertEqual(self.readback(), b"first")

    def test_redirected_stdout_leaves_sentinel(self):
        for destination in ("pipe", "file"):
            with self.subTest(destination=destination), tempfile.TemporaryFile() as output:
                sentinel = self.seed()
                child_output = subprocess.PIPE if destination == "pipe" else output
                result = subprocess.run([str(PRODUCT), "first"], stdin=subprocess.DEVNULL,
                                        stdout=child_output, stderr=subprocess.PIPE,
                                        env=product_environment(None), check=False, timeout=5)
                output.seek(0)
                stdout = result.stdout if destination == "pipe" else output.read()
                self.assertEqual((result.returncode, stdout, result.stderr), (0, b"first\n", b""))
                self.assertEqual(self.readback(), sentinel)

    def test_no_result_leaves_sentinel(self):
        cases = (
            ([], 0, HELP, b""),
            (["--help"], 0, HELP, b""),
            (["--version"], 0, None, b""),
            (["--"], 2, b"", b"np: error: No path provided; see --help\n"),
            (["first", "--unknown"], 2, b"", b"np: error: Unknown option; see --help\n"),
            (["-"], 0, b"", b""),
            ([""], 1, b"", diagnostic("operand 1", "path is empty")),
        )
        for operands, status, output, error in cases:
            with self.subTest(operands=operands):
                sentinel = self.seed()
                result = run_with_file_input(operands)
                if output is None:
                    self.assertRegex(
                        result[1],
                        rb"\Anp - Path Normalizer for macOS \(ver\. [^\n]+\)\n"
                        rb"https://github.com/kippesp/normpath\n\Z")
                else:
                    self.assertEqual(result[1], output)
                self.assertEqual((result[0], result[2]), (status, error))
                self.assertEqual(self.readback(), sentinel)

    def test_rejection_copies_only_delivered_results(self):
        self.seed()
        result = run_with_file_input(["first", "", "last"])
        self.assertEqual(result, (1, b"first\nlast\n", diagnostic("operand 2", "path is empty")))
        self.assertEqual(self.readback(), b"first\nlast")

    def test_read_abort_after_delivery_leaves_sentinel(self):
        sentinel = self.seed()
        read, write = os.pipe()
        try:
            # Keep the writer open so the empty nonblocking read fails instead
            # of returning EOF. The first operand is delivered before stdin.
            os.set_blocking(read, False)
            result = run_terminal(["first", "-"], read, product_environment(None))
        finally:
            os.close(read)
            os.close(write)
        self.assertEqual(result, (2, b"first\n", b"np: error: standard input read failed\n"))
        self.assertEqual(self.readback(), sentinel)


if __name__ == "__main__":
    if os.environ.get("NP_TEST_REAL_CLIPBOARD") != "1":
        sys.exit(77)
    _, product_path, readback_path = sys.argv
    PRODUCT = Path(product_path).resolve()
    READBACK = Path(readback_path).resolve()
    unittest.main(argv=[__file__])
