//! The diagnostic fixture marks the paint of the target page's first visible
//! row. GPUI presents this new scene on the same Wayland surface.
use gpui_kit::{Bounds, Pixels, Window};
use std::{cell::{Cell, RefCell}, fs::File, io::Write};
#[path = "surface-feedback.rs"]
mod feedback;
use feedback::{SurfaceFeedback, monotonic_ns};

#[derive(Clone, Copy)]
pub struct Page {
    seq: u64,
    offset: u32,
    first: usize,
    dispatch_ns: u64,
    down: bool,
}

pub struct Trace {
    surface: SurfaceFeedback,
    log: RefCell<File>,
    seq: Cell<u64>,
    pending: Cell<Option<Page>>,
}

impl Trace {
    pub fn new(window: &Window) -> Self {
        Self {
            surface: SurfaceFeedback::new(window),
            log: RefCell::new(File::create(std::env::var_os("PETAFAB_PAGE_TRACE").expect("paint trace path")).unwrap()),
            seq: Cell::new(0), pending: Cell::new(None),
        }
    }

    pub fn page(&self, top: f32, delta: f32) {
        assert!(self.pending.get().is_none(), "next page requested before paint");
        let seq = self.seq.get() + 1;
        self.seq.set(seq);
        self.pending.set(Some(Page {
            seq, offset: top as u32, first: (top / super::ROW_PITCH) as usize,
            dispatch_ns: monotonic_ns(), down: delta > 0.,
        }));
    }

    pub fn at(&self, i: usize) -> Option<Page> {
        self.pending.get().filter(|page| page.first == i)
    }

    pub fn painted(&self, page: Page, bounds: Bounds<Pixels>) {
        if self.pending.get().map(|p| p.seq) != Some(page.seq) { return; }
        // The private output uses scale 1. These are the ledger viewport's actual
        // top-left coordinates, so an overscan row or a measurement row cannot qualify.
        assert_eq!(f32::from(bounds.origin.x), 12.);
        assert_eq!(f32::from(bounds.origin.y), 12.);
        let paint_ns = monotonic_ns();
        self.surface.mark(page.seq);
        self.pending.set(None);
        writeln!(self.log.borrow_mut(),
            "{{\"seq\":{},\"key\":\"{}\",\"offset\":{},\"firstVisibleIndex\":{},\"dispatchNs\":{},\"paintNs\":{}}}",
            page.seq, if page.down { "PageDown" } else { "PageUp" }, page.offset,
            page.first, page.dispatch_ns, paint_ns).unwrap();
    }
}
