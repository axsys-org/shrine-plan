// A persistent comparison window around GPUI Kit's pinned native examples.
// stdin carries page and usable width only; the upstream controls own all input.
#[path = "../../../showcase/goobase_showcase.rs"]
mod showcase;
#[path = "../../../motion/goobase_motion.rs"]
mod motion;
#[cfg(feature = "goobase-edit-presentation")]
#[path = "../reference-edit-trace.rs"]
mod edit_trace;

use gpui::{App, AppContext as _, Context, Entity, IntoElement, ParentElement as _, Render,
           Styled as _, Window, WindowOptions, div, px, rgb};
use std::{io::{self, BufRead}, sync::Arc};

enum Sample {
    Kit(Entity<showcase::BaseShowcase>),
    Motion(Entity<motion::MotionExample>),
    GettingStarted,
    Message(String),
}

struct Reference {
    slug: String,
    width: u32,
    sample: Sample,
    showcase: Option<Entity<showcase::BaseShowcase>>,
    number_input: Option<Entity<showcase::BaseShowcase>>,
    motion: Option<Entity<motion::MotionExample>>,
    #[cfg(feature = "goobase-edit-presentation")]
    trace: Option<std::rc::Rc<edit_trace::Trace>>,
}

impl Reference {
    fn select(&mut self, slug: String, width: u32, window: &mut Window, cx: &mut Context<Self>) {
        if self.slug != slug {
            #[cfg(feature = "goobase-edit-presentation")]
            {
                if let Some(trace) = &self.trace {
                    trace.reset_page();
                } else {
                    self.trace = std::env::var_os("PETAFAB_EDIT_TRACE")
                        .map(|path| std::rc::Rc::new(edit_trace::Trace::new(window,path)));
                }
            }
            let example = slug.as_str();
            self.sample = if slug == "motion" {
                Sample::Motion(self.motion.get_or_insert_with(|| cx.new(|_| motion::new_reference())).clone())
            } else if example == "getting-started" {
                Sample::GettingStarted
            } else if example == "number-input" {
                // The standalone NumberInput initializes the shared InputState with "12".
                Sample::Kit(self.number_input.get_or_insert_with(|| {
                    cx.new(|cx| showcase::BaseShowcase::new(example, window, cx))
                }).clone())
            } else if example == "overview" || showcase::COMPONENTS.contains(&example) {
                let view = match &self.showcase {
                    Some(view) => {
                        view.update(cx, |showcase, cx| showcase.select_reference_page(example, window, cx));
                        view.clone()
                    }
                    None => {
                        let view = cx.new(|cx| showcase::BaseShowcase::new(example, window, cx));
                        self.showcase = Some(view.clone());
                        view
                    }
                };
                Sample::Kit(view)
            } else if slug == "history" || slug == "plot" {
                Sample::Message(format!("The upstream {slug} guide has no standalone native example."))
            } else {
                Sample::Message("Choose a component in the Goobase catalog.".into())
            };
            window.set_window_title(&format!("Goobase reference | GPUI Kit | {slug}"));
            self.slug = slug;
        }
        self.width = width;
        cx.notify();
    }
}

impl Render for Reference {
    fn render(&mut self, _: &mut Window, _: &mut Context<Self>) -> impl IntoElement {
        let sample = match &self.sample {
            Sample::Kit(view) => view.clone().into_any_element(),
            Sample::Motion(view) => view.clone().into_any_element(),
            // The exact Save control from website/base/getting-started.md.
            Sample::GettingStarted => div().size_full().flex().items_center().justify_center().child(
                gpui_base::Button::new("save").px_3().py_2().rounded(px(6.)).bg(rgb(0x2563eb))
                    .text_color(rgb(0xffffff)).on_click(|_, _, _| println!("save")).child("Save")
            ).into_any_element(),
            Sample::Message(message) => div().p_4().child(message.clone()).into_any_element(),
        };
        if self.slug == "sheet" {
            // The sheet positions its portal against the window edge.
            return div().size_full().flex().bg(rgb(0xffffff)).child(div().size_full().child(sample));
        }
        // The native showcase has 16 px of padding on either side of its content.
        let root = div().size_full().flex().justify_center().bg(rgb(0xffffff)).child(
            div().h_full().w(px(self.width as f32 + 32.)).max_w_full().child(sample)
        );
        #[cfg(feature = "goobase-edit-presentation")]
        if let (Some(trace), Sample::Kit(view)) = (&self.trace, &self.sample) {
            let (trace,view,slug)=(trace.clone(),view.clone(),self.slug.clone());
            return root.child(gpui::canvas(|_,_,_| (), move |_,_,window,cx|
                trace.paint(&slug,&view,window,cx)).absolute().size_full());
        }
        root
    }
}

fn main() {
    let (send, recv) = async_channel::unbounded();
    std::thread::spawn(move || {
        for line in io::stdin().lock().lines().map_while(Result::ok) {
            let Some((slug, width)) = line.split_once(' ') else { continue };
            let Ok(width) = width.parse::<u32>() else { continue };
            if send.send_blocking((slug.to_owned(), width)).is_err() { break; }
        }
    });
    let http = reqwest_client::ReqwestClient::user_agent("gpui-base/examples").unwrap();
    gpui_platform::application().with_http_client(Arc::new(http)).run(move |cx: &mut App| {
        gpui_base::init(cx);
        cx.on_window_closed(|cx, _| {
            if cx.windows().is_empty() { cx.quit(); }
        }).detach();
        let view = cx.new(|_| Reference {
            slug: String::new(), width: 700, showcase: None, number_input: None, motion: None,
            sample: Sample::Message(String::new()),
            #[cfg(feature = "goobase-edit-presentation")]
            trace: None,
        });
        let root_view = view.clone();
        let base_root = std::env::args().any(|arg| arg == "--base-root");
        let options = WindowOptions { app_id: Some("goobase-reference".into()), ..Default::default() };
        cx.spawn(async move |cx| {
            let handle: gpui::AnyWindowHandle = if base_root {
                cx.update(|cx| cx.open_window(options, move |window, cx| {
                    cx.new(|cx| gpui_base::Root::new(root_view, window, cx))
                })).await.expect("open Base Root reference").into()
            } else {
                cx.update(|cx| cx.open_window(options, move |_, _| root_view))
                    .await.expect("open standalone reference").into()
            };
            while let Ok((slug, width)) = recv.recv().await {
                if handle.update(cx, |_, window, cx| {
                    view.update(cx, |reference, cx| reference.select(slug, width, window, cx))
                }).is_err() { break; }
            }
            cx.update(|cx| cx.quit());
        }).detach();
    });
}
