# Inspect a Grove component from Foil

Run this from the Shrine checkout. No renderer or running server is needed.

```sh
x/eden-foil --mount petafab-card --mount petafab-live --repl
```

```foil
(either/ok_val (surface/view eden '/gov/card/summary '/app/card/example))
(either/ok_val (surface/view eden '/gov/card/detail '/app/card/example))
(either/ok_val (surface/view eden '/gov/card/edit '/app/card/example))
```

[The component](main.grove) declares one record and three views.
The note role inherits the title through `#with` and adds content.
[Installation](mount.foil) creates the editable instance. The inspector
is a separate mount so the component has no tooling dependency.

| View | Fields referenced by the lowered controls | Whole record | Controls |
| --- | --- | --- | --- |
| Summary | lede | No | Text |
| Detail | lede, content | No | Two text nodes and an action |
| Edit | lede, content | Yes | A group with two inputs and an action |

Change the summary to show `note.content` and restart the prompt. The read
moves to `/sys/content` without a second dependency declaration. The role
still requires both fields. A repeated slot in a parent and child is an
error. To override a value use a [property layer](../goo-paint/README.md#inherit-properties).

The prompt abbreviates nested values. Inspect a specific control or the
effective fields directly.

```foil
(either/ok_val (surface/view eden '/gov/card/edit '/app/card/example)).elements.at(2)
(either/ok_val (surface/view eden '/gov/card/summary '/app/card/example)).fields
```

Use paths relative to the current Shrine. Missing records follow Eden's
normal read errors. Handle the returned either before unwrapping arbitrary
views. For example, this record exists but is not a view.

```foil
(surface/view eden '/app/card/example '/app/card/example).is_ok
```

The result is false. Control paths describe the current lowered tree.
They do not grant permission to act. Use [live tickets](../petafab-live/README.md)
for edits against an attached window.
