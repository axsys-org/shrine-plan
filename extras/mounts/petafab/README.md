# Petafab editor service

Mount `petafab` to keep a two-field [editor session](contract.foil) in an
Eden world. [The service](editor.foil) owns the revision and selection.
[The prompt](prompt.foil) reads the session and sends operations to its
published endpoint. The [tests](tests.foil) exercise that contract without a GPU.

For an application, start in the [developer guide](../petafab-engine/DEVELOPING.md).
The [interactive editor](../petafab-editor/README.md) runs in a window.
[Live inspection](../petafab-live/README.md) attaches Eden to a running surface.
