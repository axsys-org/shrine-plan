//! Wayland presentation feedback for an explicitly marked painted scene.
use libloading::Library;
use raw_window_handle::{HasDisplayHandle, HasWindowHandle, RawDisplayHandle, RawWindowHandle};
use std::{ffi::c_void, sync::OnceLock};

type Feedback = unsafe extern "C" fn(*mut c_void, *mut c_void, u64);
// The Wayland display owns proxies containing interface tables from this DSO.
// The toolkit tears down that display after dropping its application views.
static PROTOCOL: OnceLock<Library> = OnceLock::new();

pub fn monotonic_ns() -> u64 {
    let mut time = libc::timespec { tv_sec: 0, tv_nsec: 0 };
    assert_eq!(unsafe { libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut time) }, 0);
    time.tv_sec as u64 * 1_000_000_000 + time.tv_nsec as u64
}

pub struct SurfaceFeedback {
    feedback: Feedback,
    display: *mut c_void,
    surface: *mut c_void,
}

impl SurfaceFeedback {
    pub fn new(window: &(impl HasWindowHandle + HasDisplayHandle)) -> Self {
        let RawWindowHandle::Wayland(window_handle) =
            HasWindowHandle::window_handle(window).unwrap().as_raw() else { panic!("Wayland required") };
        let RawDisplayHandle::Wayland(display_handle) =
            window.display_handle().unwrap().as_raw() else { panic!("Wayland required") };
        let library = PROTOCOL.get_or_init(|| unsafe {
            Library::new(std::env::var_os("PETAFAB_PRESENT_LIBRARY").expect("presentation hook path"))
                .expect("load the Wayland presentation hook")
        });
        let feedback: Feedback = unsafe { *library.get(b"petafab_trace_present").unwrap() };
        let display = display_handle.display.as_ptr();
        let surface = window_handle.surface.as_ptr();
        // Register wp_presentation and verify its clock before the timed keys.
        unsafe { feedback(display, surface, 0) };
        Self { feedback, display, surface }
    }

    pub fn mark(&self, seq: u64) {
        unsafe { (self.feedback)(self.display, self.surface, seq) };
    }
}
