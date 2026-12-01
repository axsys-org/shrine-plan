# Namespace chunks

Fresh Eden worlds load these files, in order:

- `eden.seed.rex`: workspace roots, service descriptions, and the greeting.
- `stdlib.seed.rex`: names and descriptions of standard cells.
- `graph.seed.rex`: names and descriptions of graph views.

`reaver/namespace-seed.rvr` reads them against the build's compiled imports,
rebases their paths beneath the node, validates every value, and composes the
records. `eden/boot` receives the complete record set, adds executable behavior
bindings and the selected HTTP port, and installs everything in one admitted
namespace commit. There is no Eden application manifest or staged mount expansion.
The application-mounting `pact` behavior remains available to applications.

Seed edits affect fresh worlds. Saved-world resume launches saved records and
code; live core reload refreshes behavior bindings without reinstalling defaults.
Seeds are read from the staged source tree at fresh boot, so changing only a seed
requires no compiler/library cache invalidation.

## Format

```rex
- stdlib/base

+ config/example
  = /sys/lede (pails/t "Example")
  = start (pails/p '~/app/chat/general)

+ app/chat
  + general
    = /sys/content (pails/t "Hello")
  + empty
```

`- module` imports types and constructors from an artifact in the selected build.
Imports do not read source files or trigger compilation. Each file declares its
own imports; later files do not inherit earlier files' scope.

`+ path` declares a record relative to its enclosing record, or the supplied
load root. `+ .` declares that root itself. Empty records exist; undeclared
intermediate paths remain structural. Absolute record paths are rejected.

`= slot value` assigns one literal slot path. `/sys/lede` always means that slot,
regardless of the enclosing record. `theme` and `/theme` name the same slot.

Values are Foil literals, rows, and typed data constructors. Each slot must hold
a `pail`; constructor fields must satisfy their declared types. Constructor
identities come from the selected compiled definitions. The loader checks the
surface syntax and interprets only literal and constructed-row typed nodes;
it never lowers or evaluates seed expressions. Functions, value bindings,
lambdas, casts, reflection, and pins are outside this initial subset.

A quoted path beginning `~/` is expanded against the load root, including inside
nested typed data. It never uses the enclosing record as its base. Ordinary
absolute paths remain absolute, and strings are never rewritten. Forward path
references are allowed; loading a path does not read its target.

Duplicate records or slots within a file are errors. Across files, later values
replace earlier values at the same slot; omitted slots remain, and an empty
record declaration never clears an earlier record. Every file is validated
before any installation. `namespace-seed/read` and `compose` expose the pure
record/slot representation; `records` converts it to this build's myths, and
`load` combines reading files and conversion.

The example in `extras/shuin/examples/namespace.seed.rex` also describes the
intended live-import and export contracts. This bootstrap reader does not expose
a live write API or an exporter. A live importer should fill absent slots by
default and require an explicit override mode; it must still use namespace
admission and publish only a complete successful candidate.
