//! Platform-neutral source assertions. Preserve every byte except the CR in CRLF.
pub(crate) const fn len(input: &str) -> usize {
    let input = input.as_bytes();
    let mut i = 0;
    let mut n = 0;
    while i < input.len() {
        if input[i] == b'\r' && i + 1 < input.len() && input[i + 1] == b'\n' {
            i += 1;
        }
        i += 1;
        n += 1;
    }
    n
}
pub(crate) const fn bytes<const N: usize>(s: &str) -> [u8; N] {
    let s = s.as_bytes();
    let mut result = [0; N];
    let mut read = 0;
    let mut write = 0;
    while read < s.len() {
        if s[read] == b'\r' && read + 1 < s.len() && s[read + 1] == b'\n' {
            read += 1;
        }
        result[write] = s[read];
        read += 1;
        write += 1;
    }
    assert!(write == N);
    result
}

macro_rules! source_fixture {
    ($s:expr) => {{
        const SOURCE: &str = $s;
        const N: usize = crate::source_fixture::len(SOURCE);
        const BYTES: [u8; N] = crate::source_fixture::bytes(SOURCE);
        match std::str::from_utf8(&BYTES) {
            Ok(text) => text,
            Err(_) => panic!("source fixture no longer UTF-8"),
        }
    }};
}

#[test]
fn source_fixture_changes_only_crlf() {
    const A: &str = source_fixture!("行\r\n  a/b\\c\r t\n");
    assert_eq!(A, "行\n  a/b\\c\r t\n");
    assert_eq!(source_fixture!(""), "");
    assert_eq!(source_fixture!("line\n"), "line\n");
    assert_ne!(source_fixture!("bad();\r\n"), "good();\n");
}
