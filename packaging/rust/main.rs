use std::{
    env,
    ffi::{c_char, c_int, CString},
    os::unix::ffi::OsStrExt,
    process::ExitCode,
    ptr,
};

extern "C" {
    fn opencia_main(argc: c_int, argv: *mut *const c_char) -> c_int;
}

fn main() -> ExitCode {
    let args: Vec<_> = env::args_os()
        .map(|s| CString::new(s.as_bytes()).unwrap())
        .collect();
    let mut argv: Vec<_> = args.iter().map(|s| s.as_ptr()).collect();
    argv.push(ptr::null());
    // SAFETY: the C++ entry reads argv synchronously, never mutates the strings,
    // catches exceptions and returns before the owned C strings go out of scope.
    let code = unsafe { opencia_main(args.len() as c_int, argv.as_mut_ptr()) };
    ExitCode::from(code as u8)
}
