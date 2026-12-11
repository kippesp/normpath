"""Parse only controlled np fixture output in noninteractive /bin/bash."""

import argparse
from pathlib import Path
import subprocess
import tempfile
import unittest

from macos_fixtures import success_cases


PRODUCT = None
BASH = "/bin/bash"


class MacShellTests(unittest.TestCase):
    def test_documented_single_quoted_unc_input(self):
        result = subprocess.run(
            [BASH, "--noprofile", "--norc", "-c",
             r'''exec "$1" '\\windows-server\mnt\dir1\dir2' ''', "np-example", str(PRODUCT)],
            env={"PATH": "/usr/bin:/bin", "LC_ALL": "C", "NP_COPY_TO_CLIPBOARD": "0"},
            capture_output=True, timeout=5, check=False)
        self.assertEqual((result.returncode, result.stdout, result.stderr),
                         (0, b"smb://windows-server/mnt/dir1/dir2\n", b""))

    def test_argument_bytes_through_bash(self):
        # Do not source startup files, exported functions or shell options.
        environment = {"PATH": "/usr/bin:/bin", "LC_ALL": "C"}
        with tempfile.TemporaryDirectory(prefix="np-shell-") as directory:
            # An unquoted glob must expand, so accidental bare output is observable.
            Path(directory, "glob-match").touch()
            for text, value, spelling in success_cases():
                routes = [("argv", ["--", text.decode()], b"")]
                if b"\n" not in text:
                    routes.append(("stdin", ["-"], text + b"\n"))
                for route, operands, data in routes:
                    with self.subTest(text=text, route=route):
                        result = subprocess.run([str(PRODUCT), *operands], input=data,
                                                capture_output=True, timeout=10, check=False)
                        self.assertEqual((result.returncode, result.stdout, result.stderr),
                                         (0, spelling + b"\n", b""))
                        # Remove only the product's terminator, never split embedded LF.
                        # The fixed harness emits count + NUL-delimited argument bytes.
                        script = (b"set -- " + result.stdout[:-1] +
                                  b"\nbuiltin printf '%s\\0' \"$#\" \"$@\"\n")
                        parsed = subprocess.run(
                            [BASH, "--noprofile", "--norc", "-c", script],
                            cwd=directory, env=environment, capture_output=True,
                            timeout=5, check=False)
                        self.assertEqual((parsed.returncode, parsed.stdout, parsed.stderr),
                                         (0, b"1\0" + value + b"\0", b""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--product", type=Path, required=True)
    PRODUCT = parser.parse_args().product.resolve()
    print(subprocess.check_output([BASH, "--version"], timeout=5).decode().splitlines()[0],
          flush=True)
    unittest.main(argv=[__file__])
