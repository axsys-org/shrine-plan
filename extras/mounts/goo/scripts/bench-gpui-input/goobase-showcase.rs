// Compiled beside the pinned showcase so navigation can use its real page type.
include!("mod.rs");

impl BaseShowcase {
    #[cfg(feature = "goobase-edit-presentation")]
    pub(super) fn edit_trace_state(&self, slug: &str, cx: &gpui::App) -> Option<crate::edit_trace::State> {
        let (text, range) = match slug {
            "input" => { let s=self.input.read(cx); (s.text().len(), s.selected_range()) },
            "textarea" => { let s=self.textarea.read(cx); (s.text().len(), s.selected_range()) },
            "editor" => { let s=self.editor.read(cx); (s.text().len(), s.selected_range()) },
            _ => return None,
        };
        Some(crate::edit_trace::State { text_bytes: text, start: range.start, end: range.end })
    }
    pub(super) fn select_reference_page(&mut self, name: &str, window: &mut Window, cx: &mut Context<Self>) {
        let showcase = cx.weak_entity();
        self.pages.update(cx, |pages, cx| {
            pages.clear(cx);
            let page = cx.new(|_| ComponentPage::new(name, showcase));
            pages.push(page, NavMotion::Immediate, cx);
        });
        match name {
            "input" => self.input.update(cx, |input, cx| input.focus(window, cx)),
            "textarea" => self.textarea.update(cx, |input, cx| input.focus(window, cx)),
            "editor" => self.editor.update(cx, |input, cx| input.focus(window, cx)),
            "otp-input" => self.otp.update(cx, |input, cx| input.focus(window, cx)),
            "time-field" => self.time_field.update(cx, |input, cx| input.focus(window, cx)),
            _ => {}
        }
    }
}
