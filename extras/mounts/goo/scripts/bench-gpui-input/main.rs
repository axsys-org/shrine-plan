use gpui_kit::assets::Assets;
use gpui_kit::component::{button::Button, input::{Input, InputState}, *};
use gpui_kit::component::{checkbox::Checkbox, progress::Progress, slider::{Slider, SliderState}, switch::Switch};
use gpui_kit::*;
use std::{borrow::Cow, collections::BTreeMap, path::PathBuf, rc::Rc};
#[cfg(feature = "petafab-presentation")]
mod presentation;

struct Editor {
    lede: Entity<InputState>,
    content: Entity<InputState>,
}

impl Render for Editor {
    fn render(&mut self, _: &mut Window, _: &mut Context<Self>) -> impl IntoElement {
        let row = |label: &'static str, top: f32, selected: bool| {
            let item = div()
                .absolute().left(px(12.)).right(px(12.)).top(px(top)).h(px(16.))
                .text_size(px(11.)).text_color(rgb(0x3c5750))
                .child(label);
            if selected {
                item.bg(rgb(0xf0f7f7)).border_1().border_color(rgb(0x628cf4)).rounded(px(4.))
            } else { item }
        };
        let field = |label: &'static str, top: f32, state: &Entity<InputState>| {
            let input = Styled::h(Input::new(state).aria_label(label).small(), px(38.))
                .px(px(7.)).text_size(px(12.)).font_family("Inter")
                .text_color(rgb(0x354e41)).bg(rgb(0xfffefa));
            div().absolute().left(px(12.)).top(px(top)).w(px(290.)).h(px(38.))
                .child(input)
        };
        div().size_full().relative().bg(rgb(0xffffff)).font_family("Inter")
            .child(row("First note", 12., true))
            .child(row("Second note", 36., false))
            .child(field("Lede", 64., &self.lede))
            .child(field("Content", 118., &self.content))
            .child(div().absolute().left(px(314.)).top(px(120.)).w(px(102.)).h(px(34.))
                .child(Button::new("save").accessibility_label("Save and read").small().w_full()
                    .h(px(34.)).child(div().text_size(px(11.)).child("Save and read"))))
    }
}

struct Settings {
    radius: Entity<SliderState>,
    snap: bool,
    live: bool,
}

impl Render for Settings {
    fn render(&mut self, _: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let group = |x: f32, y: f32, width: f32, height: f32| {
            div().absolute().left(px(x)).top(px(y)).w(px(width)).h(px(height))
                .flex().items_center()
        };
        let snap = Checkbox::new("snap")
            .label("Snap to grid")
            .checked(self.snap)
            .on_change(cx.listener(|state, value, _, cx| {
                state.snap = *value;
                cx.notify();
            }));
        let live = Switch::new("live")
            .label("Live preview")
            .checked(self.live)
            .on_change(cx.listener(|state, value, _, cx| {
                state.live = *value;
                cx.notify();
            }));
        div().size_full().relative().bg(rgb(0xffffff)).font_family("Inter")
            .child(group(16., 137.4, 236., 38.).child(snap))
            .child(group(12., 12., 240., 38.)
                .child(Slider::new(&self.radius).horizontal().accessibility_label("Corner radius")))
            .child(group(12., 66., 57., 33.4)
                .child(Button::new("apply").label("Apply").small()))
            .child(group(12., 115.4, 120., 6.)
                .child(Progress::new("completed").value(25.).accessibility_label("Plates inked")))
            .child(group(16., 191.4, 236., 38.).child(live))
    }
}

const ROW_PITCH: f32 = 48.;
const PANE_HEIGHT: f32 = 240.;

struct RowPane {
    #[cfg(feature = "petafab-presentation")]
    trace: Rc<presentation::Trace>,
    sizes: Rc<Vec<gpui_kit::Size<Pixels>>>,
    scroll: VirtualListScrollHandle,
    focus: FocusHandle,
    parked: Option<usize>,
    editors: BTreeMap<usize, Entity<InputState>>,
}

impl RowPane {
    fn new(count: usize, start: usize, window: &mut Window, cx: &mut Context<Self>) -> Self {
        let focus = cx.focus_handle();
        focus.focus(window, cx);
        let scroll = VirtualListScrollHandle::new();
        scroll.set_offset(point(px(0.), px(-(start as f32) * ROW_PITCH)));
        Self {
            #[cfg(feature = "petafab-presentation")]
            trace: Rc::new(presentation::Trace::new(window)),
            sizes: Rc::new(vec![size(px(616.), px(ROW_PITCH)); count]),
            scroll,
            focus,
            parked: None,
            editors: BTreeMap::new(),
        }
    }

    fn page(&mut self, delta: f32, window: &mut Window, cx: &mut Context<Self>) {
        let max = (self.sizes.len() as f32 * ROW_PITCH - PANE_HEIGHT).max(0.);
        let top = (-f32::from(self.scroll.offset().y) + delta).clamp(0., max);
        #[cfg(feature = "petafab-presentation")]
        self.trace.page(top, delta);
        let focused = self.editors.iter().find(|(_, editor)| editor.focus_handle(cx).is_focused(window));
        let editing = focused.map(|(i, _)| *i).or(self.parked);
        if let Some(i) = editing {
            let row_top = i as f32 * ROW_PITCH;
            if row_top < top || row_top >= top + PANE_HEIGHT {
                self.parked = Some(i);
                self.focus.focus(window, cx);
            } else if self.parked.take().is_some() {
                self.editors[&i].update(cx, |input, cx| input.focus(window, cx));
            }
        }
        self.scroll.set_offset(point(px(0.), px(-top)));
        cx.notify();
    }
}

impl Render for RowPane {
    fn render(&mut self, _: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let list = v_virtual_list(cx.entity(), "row-list", self.sizes.clone(), |pane, range, window, cx| {
            // Kit also asks for a single measurement row when sizing the list.
            // Evict unchanged editors in batches while keeping every draft and its selection.
            if pane.editors.len() > 32 {
                pane.editors.retain(|i, editor| range.contains(i) || pane.parked == Some(*i)
                    || editor.focus_handle(cx).is_focused(window)
                    || editor.read(cx).value().as_ref() != format!("Row {}", i + 1));
            }
            range.map(|i| {
                let label = format!("Row {}", i + 1);
                let editor = pane.editors.entry(i).or_insert_with(|| {
                    cx.new(|cx| InputState::new(window, cx).default_value(label.clone()))
                });
                let input = Styled::h(Input::new(editor).aria_label(label).small(), px(38.))
                    .w_full().px(px(7.)).text_size(px(12.)).font_family("Inter")
                    .text_color(rgb(0x354e41)).bg(rgb(0xfffefa));
                let row = div().id(("row", i)).w_full().h(px(ROW_PITCH)).child(input);
                #[cfg(feature = "petafab-presentation")]
                let row = if let Some(page) = pane.trace.at(i) {
                    let trace = Rc::clone(&pane.trace);
                    row.child(canvas(|_, _, _| (), move |bounds, _, _, _| trace.painted(page, bounds))
                        .absolute().left_0().top_0().size(px(1.)))
                } else { row };
                row
            }).collect()
        }).track_scroll(&self.scroll);
        div().size_full().relative().bg(rgb(0xffffff)).track_focus(&self.focus)
            .capture_key_down(cx.listener(|pane, event: &KeyDownEvent, window, cx| {
                let delta = match event.keystroke.key.as_str() {
                    "pagedown" => PANE_HEIGHT,
                    "pageup" => -PANE_HEIGHT,
                    _ => return,
                };
                pane.page(delta, window, cx);
                cx.stop_propagation();
                window.prevent_default();
            }))
            .child(div().absolute().left(px(12.)).right(px(12.)).top(px(12.)).h(px(PANE_HEIGHT))
                .overflow_hidden().child(list))
    }
}

fn main() {
    let fonts = PathBuf::from(std::env::args_os().nth(1).or_else(|| std::env::var_os("PETAFAB_FONT_DIR"))
        .expect("supply Goo's pinned font directory as argv[1] or PETAFAB_FONT_DIR"));
    gpui_kit::application().with_assets(Assets).run(move |cx| {
        let fonts = ["400", "550", "650"].into_iter().map(|weight| {
            Cow::Owned(std::fs::read(fonts.join(format!("goo-Sans{weight}.ttf"))).expect("read Goo font"))
        }).collect();
        cx.text_system().add_fonts(fonts).expect("register Goo fonts");
        gpui_kit::init(cx);
        let options = WindowOptions {
            app_id: Some("petafab-kit-input".into()),
            window_bounds: Some(WindowBounds::centered(None, size(px(640.), px(760.)), cx)),
            titlebar: None,
            ..Default::default()
        };
        let control = std::env::var("PETAFAB_KIT_CONTROL");
        if control.as_deref() == Ok("virtual-list") {
            let count: usize = std::env::var("PETAFAB_LIST_ROWS").expect("set PETAFAB_LIST_ROWS")
                .parse().expect("row count must be a positive integer");
            assert!(count > 0);
            let start: usize = std::env::var("PETAFAB_LIST_START").unwrap_or_else(|_| "0".into())
                .parse().expect("start must be a zero-based row index");
            assert!(start < count);
            gpui_kit::open_window(options, cx, move |window, cx| {
                window.set_window_title("Kit input benchmark");
                cx.new(|cx| RowPane::new(count, start, window, cx))
            }).detach_and_log_err(cx);
            return;
        }
        if control.as_deref() == Ok("checkbox") {
            gpui_kit::open_window(options, cx, |window, cx| {
                window.set_window_title("Kit input benchmark");
                cx.new(|cx| Settings {
                    radius: cx.new(|_| SliderState::new().min(0.).max(12.).step(1.).default_value(0.)),
                    snap: false,
                    live: true,
                })
            }).detach_and_log_err(cx);
            return;
        }
        gpui_kit::open_window(options, cx, |window, cx| {
            window.set_window_title("Kit input benchmark");
            cx.new(|cx| {
                let lede = cx.new(|cx| InputState::new(window, cx).default_value("First note"));
                let content = cx.new(|cx| InputState::new(window, cx).default_value("Hello from Grove."));
                content.update(cx, |state, cx| state.focus(window, cx));
                Editor { lede, content }
            })
        }).detach_and_log_err(cx);
    });
}
