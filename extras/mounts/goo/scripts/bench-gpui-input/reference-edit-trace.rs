//! Paint-time witness for the reference companion. No extra invalidate or input handler.
#[path = "surface-feedback.rs"]
mod feedback;

use feedback::{SurfaceFeedback, monotonic_ns};
use gpui::{App, Window};
use std::{cell::{Cell, RefCell}, fs::File, io::Write};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct State {
    pub text_bytes: usize,
    pub start: usize,
    pub end: usize,
}

pub struct Trace {
    feedback: SurfaceFeedback,
    log: RefCell<File>,
    seq: Cell<u64>,
    prior: Cell<Option<State>>,
    probe_cost: Option<RefCell<File>>,
}

impl Trace {
    pub fn reset_page(&self) { self.prior.set(None); }

    pub fn new(window: &Window, path: std::ffi::OsString) -> Self {
        let probe_cost=std::env::var_os("PETAFAB_PROBE_COST")
            .map(|path| RefCell::new(File::create(path).unwrap()));
        Self { feedback: SurfaceFeedback::new(window), log: RefCell::new(File::create(path).unwrap()),
               seq: Cell::new(0), prior: Cell::new(None), probe_cost }
    }

    pub fn paint(&self, slug: &str, sample: &gpui::Entity<super::showcase::BaseShowcase>,
                 window: &mut Window, cx: &mut App) {
        let entry = self.probe_cost.as_ref().map(|_| monotonic_ns());
        let state = if matches!(slug, "text-view" | "text-selection") {
            let end = gpui_base::TextSelection::selected_text(window, cx).len();
            State { text_bytes: 0, start: 0, end }
        } else if let Some(value) = sample.read(cx).edit_trace_state(slug, cx) {
            value
        } else { return; };
        if let (Some(log), Some(entry)) = (&self.probe_cost,entry) {
            let read_end=monotonic_ns();
            writeln!(log.borrow_mut(), "{{\"entryNs\":{entry},\"readEndNs\":{read_end}}}").unwrap();
        }
        let Some(prior) = self.prior.replace(Some(state)) else { return };
        if state == prior { return; }
        let key = if state.text_bytes > prior.text_bytes { "TextInput" }
                  else if state.text_bytes < prior.text_bytes { "Backspace" }
                  else { "Drag" };
        let seq = self.seq.get()+1;
        self.seq.set(seq);
        let paint = monotonic_ns();
        self.feedback.mark(seq);
        writeln!(self.log.borrow_mut(),
                 "{{\"seq\":{seq},\"key\":\"{key}\",\"paintNs\":{paint},\"before\":[{},{},{}],\"after\":[{},{},{}]}}",
                 prior.text_bytes, prior.start, prior.end, state.text_bytes, state.start, state.end).unwrap();
    }
}
