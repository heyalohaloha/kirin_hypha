// Thread-local numeric locale only; no setlocale or process environment mutation.
struct NumericLocale {
    previous: libc::locale_t,
    active: libc::locale_t,
}
impl NumericLocale {
    fn new(name: &std::ffi::CStr) -> Option<Self> {
        unsafe {
            let active =
                libc::newlocale(libc::LC_NUMERIC_MASK, name.as_ptr(), std::ptr::null_mut());
            if active.is_null() {
                return None;
            }
            let previous = libc::uselocale(active);
            if previous.is_null() {
                libc::freelocale(active);
                return None;
            }
            Some(Self { previous, active })
        }
    }
}
impl Drop for NumericLocale {
    fn drop(&mut self) {
        unsafe {
            libc::uselocale(self.previous);
            libc::freelocale(self.active);
        }
    }
}
#[test]
fn auto_bundle_file_roundtrip_is_identical_under_real_comma_locale() {
    let c = NumericLocale::new(c"C").expect("C numeric locale");
    assert_eq!(
        unsafe { libc::strtod(c"0.5".as_ptr(), std::ptr::null_mut()) },
        0.5
    );
    let baseline = roundtrip_accepted_rows();
    drop(c);
    let required = std::env::var("HYPHA_TEST_COMMA_NUMERIC_LOCALE").ok();
    let comma = match required.as_deref() {
        Some(name) => NumericLocale::new(&std::ffi::CString::new(name).unwrap()),
        None => NumericLocale::new(c"de_DE.UTF-8").or_else(|| NumericLocale::new(c"fr_FR.UTF-8")),
    };
    let Some(_scope) = comma else {
        assert!(
            required.is_none(),
            "required comma locale unavailable: {required:?}"
        );
        eprintln!("No installed comma numeric locale; use HYPHA_TEST_COMMA_NUMERIC_LOCALE in a locale-equipped test job");
        return;
    };
    assert_eq!(
        unsafe { libc::strtod(c"0,5".as_ptr(), std::ptr::null_mut()) },
        0.5
    );
    assert_eq!(
        unsafe { libc::strtod(c"0.5".as_ptr(), std::ptr::null_mut()) },
        0.0
    );
    assert_eq!(roundtrip_accepted_rows(), baseline);
}
