"""Native CLI byte contracts; shell and terminal behavior have separate suites."""

import argparse
import os
from pathlib import Path
import re
import signal
import subprocess
import unittest

from macos_fixtures import rejection_cases, success_cases


PRODUCT = None
VERSION = None
HELP = (
    "np - Path Normalizer for macOS\n\n"
    "Converts Windows network paths and remote file URLs to SMB URLs.\n"
    "Decodes local file URLs and preserves other path text. Output uses\n"
    "literal Bash quoting when needed.\n\n"
    "When stdout is a terminal, np copies displayed results to the clipboard.\n"
    "Only NP_COPY_TO_CLIPBOARD=0 disables copying.\n\n"
    "USAGE: np [options] [PATH...]\n\n"
    "ARGUMENTS:\n"
    "  PATH...    Paths to convert; - reads one path per line from stdin\n\n"
    "OPTIONS:\n"
    "  -h, --help     Print help\n"
    "      --version  Print version and build information\n"
).encode()


def invoke(*operands, data=b""):
    return subprocess.run(
        [str(PRODUCT), *operands], input=data, capture_output=True, timeout=10,
        check=False,
    )


def default_sigpipe():
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)


def closed_pipe():
    """Return a write descriptor whose reader is already gone."""
    read, write = os.pipe()
    os.close(read)
    return write


def launch_with_default_sigpipe(operands, stdout, stderr, data=b""):
    """Run np as a shell would start it, with SIGPIPE at its default action.

    The stream unit tests prepare their own process, so only this launch
    proves that product startup ignores SIGPIPE before writing.
    """
    with subprocess.Popen([str(PRODUCT), *operands], stdin=subprocess.PIPE,
                          stdout=stdout, stderr=stderr,
                          preexec_fn=default_sigpipe) as child:
        if data:
            child.stdin.write(data)
            child.stdin.flush()
        try:
            # Keep stdin open and unfinished: an unwanted read times out.
            child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            child.kill()
            raise
        output = child.stdout.read() if child.stdout else b""
        error = child.stderr.read() if child.stderr else b""
    return child.returncode, output, error


def diagnostic(location, reason):
    return f"np: error: {location}: {reason}\n".encode()


class MacCliTests(unittest.TestCase):
    def check_success(self, operands, expected, data=b""):
        result = invoke(*operands, data=data)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, expected)
        self.assertEqual(result.stderr, b"")

    def test_help_and_version(self):
        for operands in ([], ["-h"], ["--help"], ["--version", "--help"]):
            with self.subTest(operands=operands):
                self.check_success(operands, HELP)
        result = invoke("--version")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stderr, b"")
        self.assertRegex(
            result.stdout,
            rb"\Anp - Path Normalizer for macOS \(ver\. "
            + re.escape(VERSION.encode())
            + rb" - [0-9a-f]{7}(?:-dev)?\)\n"
            + rb"https://github.com/kippesp/normpath\n\Z",
        )

    def test_information_and_usage_do_not_wait_for_stdin(self):
        for operands, status in ((["--help", "-"], 0),
                                 (["--version", "-"], 0),
                                 (["--help", "--unknown", "-"], 2)):
            with self.subTest(operands=operands):
                child = subprocess.Popen(
                    [str(PRODUCT), *operands], stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                )
                try:
                    # Keep stdin open and empty until exit: closing it would hide a read.
                    self.assertEqual(child.wait(timeout=5), status)
                finally:
                    if child.poll() is None:
                        child.kill()
                    _, error = child.communicate(timeout=5)
                self.assertEqual(error, b"" if status == 0 else
                                 b"np: error: Unknown option; see --help\n")

    def test_conversion_and_control_matrix(self):
        for text, _, spelling in success_cases():
            with self.subTest(text=text, route="argv"):
                self.check_success(["--", text.decode()], spelling + b"\n")
            if b"\n" not in text:
                with self.subTest(text=text, route="stdin"):
                    self.check_success(["-"], spelling + b"\n", text + b"\n")

    def test_rejection_matrix_continues_on_both_routes(self):
        for text, reason in rejection_cases():
            routes = []
            if b"\0" not in text:
                routes.append(("argv", ["--", "first", text.decode(), "last"], b"",
                               "operand 2"))
            if b"\n" not in text:
                routes.append(("stdin", ["-"], b"first\n" + text + b"\nlast\n",
                               "stdin line 2"))
            for route, operands, data, location in routes:
                with self.subTest(text=text, route=route):
                    result = invoke(*operands, data=data)
                    self.assertEqual((result.returncode, result.stdout, result.stderr),
                                     (1, b"first\nlast\n", diagnostic(location, reason)))

    def test_physical_lines_and_unterminated_records(self):
        for ending in (b"\n", b"\r\n"):
            for final in (b"", ending):
                self.check_success(["-", "tail", "-"], b"first\nsecond\ntail\n",
                                   b"\xef\xbb\xbffirst" + ending + b"second" + final)
        self.check_success(["-"], b"'a\rb'\n'last\r'\n", b"a\rb\nlast\r")
        self.check_success(["-"], b"first\nsecond\n", b"first\nsecond\n")
        result = invoke("-", data=b"first\n\xe2\x82")
        self.assertEqual((result.returncode, result.stdout, result.stderr),
                         (1, b"first\n", diagnostic("stdin line 2", "ill-formed UTF-8")))

    def test_whole_invocation_validation_and_literal_operands(self):
        cases = (
            (("first", "--unknown"), b"np: error: Unknown option; see --help\n"),
            (("--version", "--unknown"), b"np: error: Unknown option; see --help\n"),
            (("--",), b"np: error: No path provided; see --help\n"),
        )
        for operands, expected in cases:
            with self.subTest(operands=operands):
                result = invoke(*operands)
                self.assertEqual(result.returncode, 2)
                self.assertEqual(result.stdout, b"")
                self.assertEqual(result.stderr, expected)
        self.check_success(["--", "--help", "-literal", "./-"],
                           b"--help\n-literal\n./-\n")

    def test_conversion_families_through_argv_and_stdin(self):
        examples = (
            (r"\\server\share\dir", b"smb://server/share/dir"),
            (r"\\server/share\My Folder", b"smb://server/share/My%20Folder"),
            ("file://server/My%20Share/dir", b"smb://server/My%20Share/dir"),
            ("smb://server/share/R&D", b"'smb://server/share/R&D'"),
            ("file:///Users/me/My%20Documents", b"'/Users/me/My Documents'"),
            ("file://LOCALHOST/Users/me/My%20Documents", b"'/Users/me/My Documents'"),
            ("file:///tmp/%2520", b"/tmp/%20"),
            ("file:///tmp/%E6%BC%A2%E5%AD%97", "'/tmp/漢字'".encode()),
            ("//Users/me//dir", b"//Users/me//dir"),
            ("/Users//me/../dir.", b"/Users//me/../dir."),
            (r"C:\Users\me", br"'C:\Users\me'"),
            ("~/My Documents", b"'~/My Documents'"),
            ("/tmp/O'Brien", b"'/tmp/O'\\''Brien'"),
        )
        for text, expected in examples:
            with self.subTest(text=text):
                self.check_success([text], expected + b"\n")
                self.check_success(["-"], expected + b"\n", text.encode() + b"\n")

    def test_order_repeated_stdin_and_rejection_continuation(self):
        result = invoke("first", "-", r"\\server", "last", "-",
                        data=b"file://server/share\nfile:///tmp/%FF\nnext\n")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"first\nsmb://server/share\nnext\nlast\n")
        self.assertEqual(
            result.stderr,
            diagnostic("stdin line 2", "local URL decodes to invalid UTF-8") +
            diagnostic("operand 3", "UNC path has no server and share"),
        )

    def test_record_framing_and_utf8_recovery(self):
        self.check_success(["-"], b"first\nsecond\n'last\r'\n",
                           b"\xef\xbb\xbffirst\r\nsecond\nlast\r")
        self.check_success(["-"], b"", b"\xef\xbb\xbf")
        self.check_success(["-"], b"", b"")
        result = invoke("-", data=b"first\n\xff\n\nlast\n")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"first\nlast\n")
        self.assertEqual(
            result.stderr,
            diagnostic("stdin line 2", "ill-formed UTF-8") +
            diagnostic("stdin line 3", "path is empty"),
        )

    def test_nul_and_decoded_utf8_reject_without_echoing_input(self):
        cases = (
            (b"a\0b\nlast\n", "path contains a NUL byte"),
            (b"file:///tmp/%00\nlast\n", "path contains a NUL byte"),
            (b"file://localhost/tmp/%00\nlast\n", "path contains a NUL byte"),
            (b"file:///tmp/%FF\nlast\n", "local URL decodes to invalid UTF-8"),
            (b"file://localhost/tmp/%FF\nlast\n", "local URL decodes to invalid UTF-8"),
        )
        for data, reason in cases:
            with self.subTest(data=data):
                result = invoke("-", data=data)
                self.assertEqual(result.returncode, 1)
                self.assertEqual(result.stdout, b"last\n")
                self.assertEqual(result.stderr, diagnostic("stdin line 1", reason))
        self.check_success(["smb://server/share/%00"], b"smb://server/share/%00\n")

    def test_control_values_keep_bytes_and_separate_output_terminator(self):
        for value in ("/tmp/a\nb", "/tmp/a\rb", "/tmp/a\tb", "/tmp/a\x1bb",
                      "/tmp/a\x1ab", "/tmp/a\x7fb"):
            with self.subTest(value=value):
                self.check_success([value], b"'" + value.encode() + b"'\n")
        self.check_success(["file:///tmp/a%0Ab"], b"'/tmp/a\nb'\n")
        self.check_success(["-"], b"'\x1a'\n", b"\x1a\n")


class MacBrokenPipeTests(unittest.TestCase):
    STREAM_FAILURE = rb"np: error: standard stream (write|flush) failed\n"
    REJECTION = rb"np: error: operand 1: local URL decodes to invalid UTF-8\n"

    def assert_fatal(self, status):
        self.assertNotEqual(status, -signal.SIGPIPE,
                            "np was killed by SIGPIPE; startup must ignore it")
        self.assertEqual(status, 2)

    def test_launcher_makes_sigpipe_fatal(self):
        # Without this control, a launcher that ignores SIGPIPE would let the
        # product tests pass even if np stopped ignoring it.
        write = closed_pipe()
        try:
            result = subprocess.run(["/bin/echo", "x"], stdout=write,
                                    preexec_fn=default_sigpipe, timeout=5,
                                    check=False)
        finally:
            os.close(write)
        self.assertEqual(result.returncode, -signal.SIGPIPE)

    def test_closed_stdout(self):
        for operands, prior in ((["first", "-", "later"], b""),
                                (["file:///tmp/%FF", "first", "-"], self.REJECTION),
                                ([], b""), (["--help", "-"], b""),
                                (["--version", "-"], b"")):
            with self.subTest(operands=operands):
                write = closed_pipe()
                try:
                    status, _, error = launch_with_default_sigpipe(
                        operands, write, subprocess.PIPE)
                finally:
                    os.close(write)
                self.assert_fatal(status)
                self.assertRegex(error, rb"\A" + prior + self.STREAM_FAILURE + rb"\Z")

    def test_closed_stderr(self):
        for operands, data, expected in (
                (["first", "file:///tmp/%FF", "later", "-"], b"", b"first\n"),
                (["--"], b"", b""), (["--bad"], b"", b""),
                (["first", "-", "later"], b"\xff\n", b"first\n")):
            with self.subTest(operands=operands):
                write = closed_pipe()
                try:
                    status, output, _ = launch_with_default_sigpipe(
                        operands, subprocess.PIPE, write, data)
                finally:
                    os.close(write)
                self.assert_fatal(status)
                self.assertEqual(output, expected)

    def test_closed_stdout_and_stderr(self):
        for operands in (["first", "-", "later"], ["file:///tmp/%FF", "first"]):
            with self.subTest(operands=operands):
                output, error = closed_pipe(), closed_pipe()
                try:
                    status, _, _ = launch_with_default_sigpipe(
                        operands, output, error)
                finally:
                    os.close(output)
                    os.close(error)
                self.assert_fatal(status)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--product", type=Path, required=True)
    parser.add_argument("--version", required=True)
    arguments = parser.parse_args()
    PRODUCT = arguments.product.resolve()
    VERSION = arguments.version
    unittest.main(argv=[__file__])
