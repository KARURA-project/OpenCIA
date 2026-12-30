//! Native file detection using shared OpenCV on Linux or macOS.
use std::ffi::{c_char, c_int, c_void, CStr, CString};

#[derive(Debug, PartialEq)]
pub struct Detection {
    pub shape: String,
    pub score: f64,
    /// Pixel coordinates in the original image.
    pub centroid: (f64, f64),
}

#[derive(Debug, PartialEq)]
pub enum Error {
    InteriorNul,
    Config,
    Detection,
    Native,
}
type Report = unsafe extern "C" fn(*mut c_void, *const c_char, f64, f64, f64);

extern "C" {
    fn opencia_detect_v1(
        path: *const c_char,
        config: *const c_char,
        context: *mut c_void,
        report: Report,
    ) -> c_int;
}

unsafe extern "C" fn collect(ctx: *mut c_void, shape: *const c_char, score: f64, x: f64, y: f64) {
    // SAFETY: the bridge calls synchronously with our exclusive vector and a
    // non-null, NUL-terminated shape name. No borrowed pointer escapes.
    let detections = unsafe { &mut *ctx.cast::<Vec<Detection>>() };
    let shape = unsafe { CStr::from_ptr(shape) }
        .to_string_lossy()
        .into_owned();
    detections.push(Detection {
        shape,
        score,
        centroid: (x, y),
    });
}

/// Return accepted detections, best first. Pass None for default parameters.
pub fn detect_file(path: &str, config: Option<&str>) -> Result<Vec<Detection>, Error> {
    let path = CString::new(path).map_err(|_| Error::InteriorNul)?;
    let config = CString::new(config.unwrap_or("")).map_err(|_| Error::InteriorNul)?;
    let mut results = Vec::new();
    // SAFETY: the two strings and vector outlive the synchronous call. The
    // C++ shim catches all exceptions and never retains the context.
    match unsafe {
        opencia_detect_v1(
            path.as_ptr(),
            config.as_ptr(),
            (&mut results as *mut Vec<Detection>).cast(),
            collect,
        )
    } {
        0 => Ok(results),
        1 => Err(Error::Config),
        2 => Err(Error::Detection),
        _ => Err(Error::Native),
    }
}

#[test]
fn sample_and_failures() {
    let results = detect_file(
        "../../samples/red_markers.jpg",
        Some("../../config/red_ellipses.yaml"),
    )
    .unwrap();
    assert_eq!(results.len(), 4);
    assert_eq!(results[0].shape, "ellipse");
    assert!(results[0].score > 0.9);
    assert!((results[0].centroid.0 - 330.).abs() < 2.);
    assert_eq!(detect_file("missing", None), Err(Error::Detection));
    assert_eq!(detect_file("missing", Some("missing")), Err(Error::Config));
    assert_eq!(detect_file("a\0b", None), Err(Error::InteriorNul));
}
