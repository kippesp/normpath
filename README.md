# np — Path Normalizer for Windows and macOS

`np` turns copied path text into a spelling you can use on your operating
system. On macOS, it converts Windows network paths and remote file URLs to
SMB URLs, decodes local file URLs, and preserves other path text. Its Mac
output uses literal Bash quoting where needed; see [Using np on macOS](#using-np-on-macos).

It converts text only: it does not check whether a destination exists, mount
a share, contact a server, or execute its output.

On Windows, `np` converts path spellings from coding agents or other operating
systems for use in cmd.exe or PowerShell. It converts separators, expands
a leading `~`, and translates drive spellings such as `/mnt/c/users/me` to
`C:\users\me`.  It detects whether you ran it from cmd.exe or PowerShell and
spells and quotes the result for that shell.

For example, with `USERPROFILE=C:\Users\me`:

```text
> np ~/mystuff/projects/cli_utils/normpath.git
C:\Users\me\mystuff\projects\cli_utils\normpath.git

PS> np ~/mystuff/projects/cli_utils/normpath.git
C:/Users/me/mystuff/projects/cli_utils/normpath.git
```

On Windows, `np` reads `USERPROFILE` only to
expand a leading `~`.  It checks some lexical rules but never consults the
filesystem or the current directory.  The output is not verified: it may still
be invalid or refer to a location that does not exist.

<img src="https://static.kippesp.dev/np-v1.0.0.gif" width="800" height="432"
alt="np in cmd.exe converting WSL, Git Bash, SMB, and relative paths to Windows
form, quoting a path with spaces, and rejecting a drive-relative path">

## Getting Started

`np.exe` runs on Windows 10 version 1903 or later, x64. The Windows examples
use cmd.exe unless the prompt is `PS>`; [Windows Shell-Aware Output](#windows-shell-aware-output)
describes the PowerShell differences. Native Mac builds have been tested on
macOS 26.7.1, arm64; see [macOS build prerequisites](BUILDING.md#macos-builds).

`np`, `np -h`, and `np --help` show the same usage and options.  `np --version`
shows version information.  The seven-character Git revision has a `-dev`
suffix when the checkout contains uncommitted changes or untracked files at
build time. Git-ignored files do not count.

### Installing a Release

Each [release](https://github.com/kippesp/normpath/releases) provides an
unsigned ZIP and its SHA-256 checksum file for each platform:
`np-v<version>-windows-x64.zip` and `np-v<version>-macos-arm64.zip`. Each ZIP
contains the executable, `README.md`, and `LICENSE`. The macOS executable
requires macOS 26.5 or later on Apple silicon.

The browser marks a downloaded ZIP as quarantined, and extraction carries the
mark to `np`. Gatekeeper refuses to run the unsigned, unnotarized executable
until the mark is removed. On macOS, from the download directory:

```sh
shasum -a 256 -c np-v<version>-macos-arm64.zip.sha256
unzip np-v<version>-macos-arm64.zip -d np-v<version>
xattr -d com.apple.quarantine np-v<version>/np
```

Then copy the executable to a directory on your `PATH`.

### Clipboard

When stdout is a terminal, `np` copies the displayed paths to the system clipboard.
Paste a single result to insert its full spelling, including shell quotes, without a
trailing newline.  Only the exact value `NP_COPY_TO_CLIPBOARD=0` disables copying.
Output redirected to a pipe or file skips the clipboard.  Redirecting stdin still
allows copying when stdout is a terminal.

For multiple results, `np` copies once at the end of the run, after EOF for `np -`.
Results are separated by LF on macOS and CRLF on Windows.  A multiline paste into a shell
can execute commands.  A macOS path can itself contain a literal newline.

If some inputs are rejected, the clipboard receives the successful results in order.
Help, version, empty input with no results, and an abort during traversal leave the
clipboard alone.  A run that rejects every input also skips the copy.
A failed clipboard write produces one warning on stderr and preserves the conversion
status.  After a failed native write the clipboard contents are unspecified.
When terminal stdout is inherited through SSH, the clipboard belongs to the host
running `np`.

### Building and Testing

The project uses C++23. Follow [Building and
testing np](BUILDING.md) to build the executable and run the tests and
development checks. Then copy `np.exe` (Windows) or `np` (Mac) to a directory on your `PATH`.
The executable is standalone; no installer is needed.

## Using np on macOS

Pass copied paths in single quotes to preserve their backslashes and other
shell characters. For example, in Bash:

```sh
np '\\windows-server\mnt\dir1\dir2'
# smb://windows-server/mnt/dir1/dir2

np 'file://server/My%20Share/dir'
# smb://server/My%20Share/dir

np 'file:///Users/me/My%20Documents'
# '/Users/me/My Documents'
```

The shell parses your command before `np` receives it. Unquoted backslashes
can disappear, and double quotes can collapse doubled backslashes. `np` does
not reconstruct characters removed by the shell.

| Input text received by np | Mac output |
| --- | --- |
| `\\other/share\My Folder` | `smb://other/share/My%20Folder` |
| `file://localhost/Users/me/My%20Documents` | `'/Users/me/My Documents'` |
| `file:///tmp/%2520` | `/tmp/%20` |
| `smb://server/share/R&D` | `'smb://server/share/R&D'` |
| `//server/share` | `//server/share` |
| `/Users//me/../dir.` | `/Users//me/../dir.` |
| `C:\Users\me` | `'C:\Users\me'` |
| `~/My Documents` | `'~/My Documents'` |

A UNC network path on Mac must begin with two backslashes; leading forward
slashes do not identify one. Ordinary paths retain their case, repeated
forward slashes, dot segments, tilde, and
final periods. Windows drive text is preserved rather than mapped to a Mac
directory. UNC conversion percent-encodes spaces, URL-significant filename
bytes and non-ASCII UTF-8 bytes, including those in the server name;
remote file and existing SMB URLs retain their existing escapes. Local file
URLs decode once, including those with a case-insensitive `localhost` authority.

Every accepted value uses the same Bash formatting: simple values stay bare;
spaces, shell syntax, Unicode and control bytes cause single quoting. Embedded
apostrophes use adjacent quoted segments, for example `'/tmp/O'\''Brien'`.
This preserves one argument when parsed by Bash. zsh compatibility is not
claimed. Finder's **Connect to Server** expects a URL value rather than Bash
syntax, so remove the shell quoting when transferring a quoted URL there.

Read UTF-8 paths from a file with `np - < paths.txt`, without adding quotes to
the file contents. Arguments and `-` are processed in order; another `-` after
stdin reaches EOF contributes no more paths. LF and CRLF terminate input
records, and an initial UTF-8 BOM is removed. Run `np -` for interactive input;
press **Ctrl+D** on an empty line to finish. If a line has not been submitted,
Ctrl+D delivers that text first; press it again for EOF.

Empty paths, malformed recognized URLs, network references without a share,
NUL bytes, and local URL escapes decoding to invalid UTF-8 are rejected.
Recognized file/SMB URL inputs require valid escapes and exclude credentials,
ports, IPv6 literals, queries and fragments. Raw spaces, non-ASCII characters,
backslashes and control bytes must be percent-encoded, including in local
file URLs: use `file:///Users/me/My%20Documents`, not
`file:///Users/me/My Documents`. A rejection reports its operand
or stdin line, omits the input text, and allows later inputs to continue. [Exit Status](#exit-status)
applies on both platforms.

Accepted controls such as LF, CR and TAB remain part of ordinary or decoded
local values. Each output has an appended LF; an embedded LF makes that
argument span physical lines. Bash script round trips preserve those bytes,
but pasting control bytes into an interactive terminal is not validated: the
terminal and line editor can interpret them before Bash receives the argument.

## Converting Paths on Windows

Pass one or more paths as arguments.  `np` prints each converted path on its
own line:

```text
> np C:/work/project/src
C:\work\project\src

> np src/main.cpp
src\main.cpp
```

Both `/` and `\` are accepted as separators.  `np` also recognizes Unix-style
drive spellings and removes redundant separators and `.` or `..` segments.
Relative paths stay relative; `np` never prepends the current directory.

A single period attached to the final filename is treated as sentence
punctuation and removed: `d:\dir1\dir2\dir3.` becomes `D:\dir1\dir2\dir3`.
This applies to arguments and stdin. `.` and `..` path segments keep their
normal meaning; periods inside names and UNC server/share fields are preserved.

| Input                    | Output               |
| ------------------------ | -------------------- |
| `/c/work`, `/mnt/c/work` | `C:\work`            |
| `src/../include`         | `include`            |
| `../src`                 | `..\src`             |
| `//server/share/dir`     | `\\server\share\dir` |
| `smb://server/share/dir` | `\\server\share\dir` |

`smb://server/share[/path]` also accepts a case-insensitive `smb:` prefix.
Server and share are required.  Use literal spaces; percent signs and URL
encoding are rejected.  Credentials, ports, IPv6 literals, backslashes,
queries, and fragments are unsupported in SMB inputs.

In cmd.exe, when the converted path contains a space or any of `& ( ) ^`, `np`
wraps the path in double quotes.  The input needs quotes for the same reason; cmd.exe
consumes those before `np` sees the path.  `%` and `!` do not trigger quotes,
and quoting does not suppress cmd.exe variable expansion.

```text
> np "C:/my projects/app"
"C:\my projects\app"
```

If a path is rejected, `np` reports an error on stderr and continues with any
remaining paths.

## Windows Shell-Aware Output

In PowerShell 7 and Windows PowerShell 5.1, `np` prints forward slashes.
It adds single quotes where needed to preserve the path text and doubles
embedded single quotes:

```text
PS> np "C:\my projects\app"
'C:/my projects/app'

PS> np "C:\Users\Paul's files"
'C:/Users/Paul''s files'
```

Detection uses the immediate parent process; other or unavailable parents
default to cmd.exe output.  Thus, `cmd /c np` uses cmd.exe output even when
invoked from PowerShell.

PowerShell cmdlets that take `-Path` treat `[` and `]` as wildcards; quoting
does not change that.  For such names, pass the path with `-LiteralPath`.

## Reading Paths from stdin on Windows

Use `-` to read one path per line from a UTF-8 text file.  Do not quote paths
in the file.

For example, `paths.txt`:

```text
C:/my projects/app
src/main.cpp
```

```text
> np - < paths.txt
"C:\my projects\app"
src\main.cpp
```

You can also pipe paths into `np`:

```bat
type paths.txt | np -
```

PowerShell has no `<` redirection; pipe the file instead:

```powershell
Get-Content -Encoding UTF8 paths.txt | np -
```

In Windows PowerShell 5.1, first set
`$OutputEncoding = [Text.UTF8Encoding]::new($false)` to preserve non-ASCII
characters in piped input.  PowerShell 7 already uses UTF-8.

To enter paths interactively, run `np -`.  Press **Ctrl+Z**, then **Enter**,
to end input.

## Rejected Inputs on Windows

`np` rejects these path forms:

- Drive-relative input such as `C:foo` or `C:`
- The `\\?\` and `\\.\` namespace prefixes
- UNC paths without both a server and a share
- Normalization that changes the root, such as `./c:/foo` or
  `\\server\share\..\other`

Filename components surviving normalization are rejected for:

- Prohibited characters: `< > : " | ? *` or control characters (U+0000–U+001F)
- Reserved device names, with or without an extension: `CON`, `PRN`, `AUX`,
  `NUL`, `COM1`–`COM9`, or `LPT1`–`LPT9` (case-insensitive, including the
  superscript digits `¹`, `²`, and `³` for COM and LPT)
- A trailing space or period remaining after the sentence-period removal

The drive designator and UNC server and share are root fields, not filename
components; UNC server and share fields are checked for control characters.
Length is never checked, and rejection is lexical, not a filesystem or
security check.

## Exit Status

| Status | Meaning                                                      |
| ------ | ------------------------------------------------------------ |
| 0      | All inputs converted, help/version delivered, or empty stdin |
| 1      | Processing completed with at least one input rejected        |
| 2      | Invocation aborted; takes precedence over 1                  |

Aborts include usage errors (such as `np --` without paths), stream failures,
and unexpected failures.  If an eligible run cannot retain the displayed text, or a displayed
macOS path contains ill-formed UTF-8, `np` skips the copy and warns once on normal
completion (status 0 or 1).  Failure to deliver that warning gives status 2.
Identified exhaustion allocating separate native conversion storage after delivery
also gives status 2.  On Windows this allocation precedes clipboard access.
