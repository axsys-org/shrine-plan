# Goobase in the native Petafab gallery

Open **Goobase** in the catalog, or start `petafab-gallery --page base`. Add `--compare` to follow page selections in a second, interactive GPUI Kit window. Every entry below has a native specimen. The comparison target is the upstream example rendered at scale 1. The surrounding Petafab catalog has its own navigation. Both the web preview and native upstream program use the same example source. Base leaves styling to the application. [GPUI Base](https://gpui-kit.com/base/) · [Upstream native examples at the comparison revision](https://github.com/longbridge/gpui-kit/tree/d43226f5a7be968e640e9362e0c6c775a142fed7/crates/base/examples)

The public index links 40 primitives and eight guides. Toolbar is also in the native example selector. These are gallery implementations. Published Goo forms, OS accessibility actions, mobile text services, touch behavior, bidirectional text, high contrast, dark mode, reduced motion, and image comparison at fractional display scales each need independent validation.

## Primitive inventory

| Base reference | What to inspect in Goobase | Remaining comparison |
|---|---|---|
| [Accordion](https://gpui-kit.com/base/primitives/accordion/) | Expand and collapse the example sections | Header focus and announcements |
| [Alert Dialog](https://gpui-kit.com/base/primitives/alert-dialog/) | Open the confirmation over the full gallery window and choose an action | Nested alerts and assistive-technology focus |
| [Avatar](https://gpui-kit.com/base/primitives/avatar/) | Inspect the fallback initials and frame | Loading, image failure and custom image content |
| [Button](https://gpui-kit.com/base/primitives/button/) | Try the primary and secondary controls | All pressed, disabled and focus styles |
| [Calendar](https://gpui-kit.com/base/primitives/calendar/) | Change month and select a day | Range selection, locale, date disabling and complete grid keyboard model |
| [Checkbox](https://gpui-kit.com/base/primitives/checkbox/) | Toggle the square indicator. The Petafab catalog also has a mixed-parent example | All three states across themes |
| [Collapsible](https://gpui-kit.com/base/primitives/collapsible/) | Toggle the disclosure and inspect the content bounds | Custom triggers and transitions |
| [Color Picker](https://gpui-kit.com/base/primitives/color-picker/) | Preview a swatch or enter shorthand or alpha hex and press Enter | Full HSLA manipulation and touch input |
| [Combobox](https://gpui-kit.com/base/primitives/combobox/) | Filter, highlight, commit or dismiss | Multiple selection, long menus and popup positioning |
| [Date Picker](https://gpui-kit.com/base/primitives/date-picker/) | Open the calendar and commit a date | Typed input, locale and full focus lifecycle |
| [Dialog](https://gpui-kit.com/base/primitives/dialog/) | Open the full-window backdrop, cycle focus, edit the draft and dismiss | Nested modals and platform accessibility |
| [Editor](https://gpui-kit.com/base/primitives/editor/) | Select and edit across lines in the code editor | Production highlighting, folding, diagnostics and LSP |
| [Grid Layout](https://gpui-kit.com/base/primitives/grid-layout/) | Drag, resize and push tiles around a locked tile | Exhaustive collision and responsive-layout behavior |
| [Hover Card](https://gpui-kit.com/base/primitives/hover-card/) | Hover the trigger, cross into the card and leave | Focus, edge placement and dismissal timing |
| [Input](https://gpui-kit.com/base/primitives/input/) | Edit and select project text | Masking, validation, IME and placeholder states |
| [Link](https://gpui-kit.com/base/primitives/link/) | Activate the example documentation link | Visited and platform accessibility states |
| [Nav Stack](https://gpui-kit.com/base/primitives/nav-stack/) | Push a page and follow back/forward transitions | Interrupted navigation and transition curves |
| [Number Input](https://gpui-kit.com/base/primitives/number-input/) | Type a value and use the step controls | Locale, invalid intermediate values and bounds |
| [OTP Input](https://gpui-kit.com/base/primitives/otp-input/) | Enter digits into the six-cell field | Selection, paste, masking and mobile autofill |
| [Pagination](https://gpui-kit.com/base/primitives/pagination/) | Change the current page and inspect its indicator | Boundary and overflow configurations |
| [Popover](https://gpui-kit.com/base/primitives/popover/) | Open the anchored settings surface and dismiss it | Nested and monitor-edge placements |
| [Popup](https://gpui-kit.com/base/primitives/popup/) | Open and dismiss floating content | Layer ordering and beyond-window placement |
| [Progress](https://gpui-kit.com/base/primitives/progress/) | Compare the two track, fill and label treatments | Indeterminate and themed variants |
| [Radio](https://gpui-kit.com/base/primitives/radio/) | Inspect checked and disabled markers | Screen reader state and right-to-left appearance |
| [Radio Group](https://gpui-kit.com/base/primitives/radio-group/) | Tab into the group and arrow between enabled choices | Orientation and published-form bindings |
| [Resizable](https://gpui-kit.com/base/primitives/resizable/) | Drag the divider between panes | Nested groups and keyboard resizing |
| [Scrollbar](https://gpui-kit.com/base/primitives/scrollbar/) | Drag the thumb and scroll the content | Overlay policy, touch and long-range dragging |
| [Select](https://gpui-kit.com/base/primitives/select/) | Open, move the highlight and commit a choice | Complex option layouts and accessibility |
| [Sheet](https://gpui-kit.com/base/primitives/sheet/) | Open the panel at the window edge, edit and dismiss | Transition timing and nested sheets |
| [Slider](https://gpui-kit.com/base/primitives/slider/) | Compare the 224 px track and square thumb. The original Corner radius setting also remains in Controls | Vertical, range, RTL, fine-step and accessibility variants |
| [Switch](https://gpui-kit.com/base/primitives/switch/) | Toggle the rectangular thumb and track | Transition and disabled states across themes |
| [Table](https://gpui-kit.com/base/primitives/table/) | Inspect header, body, row and cell alignment | OS table semantics and customizable cells |
| [Tabs](https://gpui-kit.com/base/primitives/tabs/) | Move focus and activate a tab from the keyboard | Orientation, disabled variants and exact focus styling |
| [Textarea](https://gpui-kit.com/base/primitives/textarea/) | Wrap, select across lines, insert a newline and scroll | Auto-grow policies, complex scripts and mobile IME |
| [Time Field](https://gpui-kit.com/base/primitives/time-field/) | Move between hour, minute and second segments | Locale, AM/PM and value normalization |
| [Toast](https://gpui-kit.com/base/primitives/toast/) | Show and dismiss the example message | Stacking, timeouts and enter/exit animation |
| [Toggle](https://gpui-kit.com/base/primitives/toggle/) | Toggle the formatting button | All disabled and keyboard focus styles |
| [Toggle Group](https://gpui-kit.com/base/primitives/toggle-group/) | Change the formatting selection | Single/multiple configurations and keyboard traversal |
| [Tooltip](https://gpui-kit.com/base/primitives/tooltip/) | Hover the trigger to show its description | Delays, keyboard discovery and boundary placement |
| [Tree](https://gpui-kit.com/base/primitives/tree/) | Select rows and expand or collapse folders | Large virtualized trees, typeahead and full keyboard coverage |

## Guides and additional showcase

| Base reference | What to inspect in Goobase | Remaining comparison |
|---|---|---|
| [Getting Started](https://gpui-kit.com/base/getting-started/) | Activate the guide’s Save button | The live comparison runs the guide’s Save snippet in GPUI Kit |
| [Text Selection](https://gpui-kit.com/base/text-selection/) | Drag across paragraphs, watch the fixed selection footer and clear it | Both native examples report an active selection. Ctrl+C placed the heading on the Wayland clipboard only in Goobase in this replay. Touch handles still need testing |
| [Motion](https://gpui-kit.com/base/motion/) | Run the six motion examples and interrupt a spring | Host-sampled curves, reduced motion and exact timing |
| [TextView](https://gpui-kit.com/base/text-view/) | Copy a passage with inline images or a table cell, hold a selection at the scroll edge, release, and activate a document link | Glyph rasterization, edge-scroll timing and Markdown extensions |
| [Virtual List](https://gpui-kit.com/base/virtual-list/) | Scroll or drag to the 100,000th customer and inspect the bounded visible rows | Variable item heights and overscroll |
| [Dock](https://gpui-kit.com/base/dock/) | Move tabs between groups, inspect the split preview, resize either axis and toggle the bottom dock | Layout serialization, additional placements and panel lifecycle |
| [History](https://gpui-kit.com/base/history/) | Navigate, branch and undo or redo grouped edits. The gallery checks the trace and 1,000-entry cap against upstream History and UndoHistory | The guide describes data structures. The gallery supplies the visual example |
| [Plot](https://gpui-kit.com/base/plot/) | Inspect the line and bars. A replay compares mark positions and nearest hover indices with the upstream scale APIs at three widths | The guide has no visual reference. Additional scales, paths, axes and animation remain |
| [Toolbar source](https://github.com/longbridge/gpui-kit/blob/d43226f5a7be968e640e9362e0c6c775a142fed7/crates/base/examples/showcase/components/toolbar.rs) | Activate New, Save, Undo and Redo, edit Search at the caret, then leave and return | At 480 logical pixels and 2× scale the visible strip measured 391 px in Goobase and 392 px in the reference. IME and RTL need separate tests |

## Reproduce

Run `extras/mounts/goo/bin/petafab-gallery --page base/dock`. Use `base/text-view` or `base/toolbar` for the other two examples. Add `--compare` only when you want to launch the upstream application. [Comparison instructions](../mounts/goo/README.md#compare-a-native-story) cover the two Rust executables.

Use `extras/mounts/petafab-engine/check foil` to exercise the actual reducers. Run `extras/mounts/petafab-engine/check --build gallery interaction` for exported sessions, navigation and browser input. See [the verification guide](../mounts/goo/README.md#verify-goobase) for pixel and accessibility checks.

The table is a review checklist. The older paired screenshots used a different catalog implementation and cannot establish parity for a current pin.
