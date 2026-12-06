"""Input, converted value and exact output spelling for native process tests."""


def success_cases():
    cases = [
        (r"\\windows-server\mnt\dir1\dir2", "smb://windows-server/mnt/dir1/dir2",
         "smb://windows-server/mnt/dir1/dir2"),
        (r"\\other/share\My Folder", "smb://other/share/My%20Folder",
         "smb://other/share/My%20Folder"),
        (r"\\server\My Share\R&D#?%.txt", "smb://server/My%20Share/R%26D%23%3F%25.txt",
         "smb://server/My%20Share/R%26D%23%3F%25.txt"),
        (r"\\sérver\漢字\é", "smb://s%C3%A9rver/%E6%BC%A2%E5%AD%97/%C3%A9",
         "smb://s%C3%A9rver/%E6%BC%A2%E5%AD%97/%C3%A9"),
        ("file://server/My%20Share/%2f%25%00", "smb://server/My%20Share/%2f%25%00",
         "smb://server/My%20Share/%2f%25%00"),
        ("FILE://Other/share/R&D", "smb://Other/share/R&D", "'smb://Other/share/R&D'"),
        ("SmB://server/share/%2F%3f", "SmB://server/share/%2F%3f", "SmB://server/share/%2F%3f"),
        ("smb://server/share/R&D", "smb://server/share/R&D", "'smb://server/share/R&D'"),
        ("smb://server/share/o'clock", "smb://server/share/o'clock", "'smb://server/share/o'\\''clock'"),
        (r"C:\Users\me\Documents", r"C:\Users\me\Documents", r"'C:\Users\me\Documents'"),
        ("~/My Documents", "~/My Documents", "'~/My Documents'"),
        ("/tmp/O'Brien", "/tmp/O'Brien", "'/tmp/O'\\''Brien'"),
        ("$HOME", "$HOME", "'$HOME'"),
        ("$(printf expanded)", "$(printf expanded)", "'$(printf expanded)'"),
        ("`printf expanded`", "`printf expanded`", "'`printf expanded`'"),
        ("* ? [ab] {a,b} (x) ; & | < >", "* ? [ab] {a,b} (x) ; & | < >",
         "'* ? [ab] {a,b} (x) ; & | < >'"),
        ('a"b!c#d=e', 'a"b!c#d=e', "'a\"b!c#d=e'"),
        ("é/漢字", "é/漢字", "'é/漢字'"),
    ]
    for value in ("//server/share", "//Users/me", "/Users//me", "/Users//me//dir",
                  "/Users/me/Documents", "./a/../b.", "C:relative", "other://host/path"):
        cases.append((value, value, value))
    for authority in ("", "localhost", "LOCALHOST"):
        for encoded, value, spelling in (
                ("/Users/Me/My%20Documents", "/Users/Me/My Documents", "'/Users/Me/My Documents'"),
                ("/tmp/%2520", "/tmp/%20", "/tmp/%20"),
                ("/tmp/%C3%A9", "/tmp/é", "'/tmp/é'"),
                ("/tmp/e%CC%81", "/tmp/é", "'/tmp/é'"),
                ("/tmp/%E6%BC%A2%E5%AD%97", "/tmp/漢字", "'/tmp/漢字'"),
                ("/tmp/%2F%3F%23", "/tmp//?#", "'/tmp//?#'")):
            cases.append(("file://" + authority + encoded, value, spelling))
    # Controls are data: ordinary/local values retain them, UNC encodes them,
    # and remote URL escapes stay textual. Raw LF cannot be one stdin record.
    for code in (*range(1, 32), 127):
        control = chr(code)
        value = "/tmp/a" + control + "b"
        encoded = f"/tmp/a%{code:02X}b"
        cases.append((value, value, "'" + value + "'"))
        for authority in ("", "localhost"):
            cases.append(("file://" + authority + encoded, value, "'" + value + "'"))
        url = f"smb://server/share/a%{code:02X}b"
        cases.append(("\\\\server\\share\\a" + control + "b", url, url))
        cases.append((url, url, url))
    return [(text.encode(), value.encode(), spelling.encode())
            for text, value, spelling in cases]


def rejection_cases():
    cases = [
        (b"", "path is empty"),
        (br"\\server", "UNC path has no server and share"),
        (b"\\\\server\\", "UNC path has no share"),
        (br"\\\share", "UNC path has no server and share"),
        (br"\\server\\share", "UNC path has no share"),
        (br"\\ser?ver\share", "UNC path has an invalid server"),
        (b"file:/server/share", "URL needs // after its scheme"),
        (b"smb:server/share", "URL needs // after its scheme"),
        (b"smb:///share", "network URL has no server"),
        (b"file://localhost", "URL has no absolute path"),
    ]
    for scheme in (b"file", b"smb"):
        for tail, reason in (
                (b"server", "URL has no absolute path"),
                (b"server/", "network URL has no share"),
                (b"server//share", "network URL has no share"),
                (b"user@server/share", "URL has an invalid authority"),
                (b"server:445/share", "URL has an invalid authority"),
                (b"[::1]/share", "URL has an invalid authority"),
                (b"server%2Fname/share", "URL has an invalid authority"),
                (b"server/share%", "URL has an invalid path"),
                (b"server/share?query", "URL has an invalid path"),
                (b"server/share#fragment", "URL has an invalid path"),
                (br"server/share\part", "URL has an invalid path"),
                (b"server/share space", "URL has an invalid path"),
                ("server/share/é".encode(), "URL has an invalid path")):
            cases.append((scheme + b"://" + tail, reason))
        for code in (*range(32), 127):
            cases.append((scheme + b"://server/share/a" + bytes([code]) + b"b",
                          "URL has an invalid path"))
    for authority in (b"", b"localhost"):
        raw_bytes = [b" ", b"\\", "é".encode()] + [bytes([code]) for code in (*range(32), 127)]
        for raw in raw_bytes:
            cases.append((b"file://" + authority + b"/tmp/a" + raw + b"b",
                          "URL has an invalid path"))
        for encoded in (b"%FF", b"%C0%AF", b"%ED%A0%80", b"%F4%90%80%80", b"%E2%82"):
            cases.append((b"file://" + authority + b"/tmp/" + encoded,
                          "local URL decodes to invalid UTF-8"))
        for encoded, reason in ((b"%00", "path contains a NUL byte"),
                                (b"%G0", "URL has an invalid path"),
                                (b"%2", "URL has an invalid path")):
            cases.append((b"file://" + authority + b"/tmp/" + encoded, reason))
    for text in (b"a\0b", b"\\\\server\\share\\a\0b"):
        cases.append((text, "path contains a NUL byte"))
    return cases
