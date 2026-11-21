# `cdata.json` usermod manifest reference

A usermod's `cdata.json` tells `tools/cdata.js` what web-UI assets to build for it.
The machine-readable contract is [`cdata.schema.json`](cdata.schema.json); this is the
human summary. A manifest must define at least one of `header` or `ui`. All file paths
are resolved relative to the manifest and may not escape the usermod folder.

Every key set below is closed: a key that is not listed fails the build, naming it — at
the top level, inside a `header` or `ui` entry, and inside their `specs`/`sources`.

## Top level

| Key | Type | Default | Meaning |
|---|---|---|---|
| `header` | array | — | Writes one `.h` into the usermod folder. Non-empty if present. |
| `ui` | array | — | Contributions folded into the core WLED UI bundle. Non-empty if present; ≤1 entry per `target`, so one usermod's load order stays visible in one list. |
| `schemaVersion` | int | `1` | Manifest version. Only `1` (or absent) is supported. |
| `$schema` | string | — | Optional editor hint, ignored by the build. |

## `header[]` — private generated headers

Compiles the usermod's own pages into a PROGMEM header for serving.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `output` | string | *required* | Generated header filename, written into the usermod folder (e.g. `example_ui.h`). Must be unique across header ops. |
| `srcDir` | string | `data` | Source folder, relative to the manifest. |
| `specs` | array | *required* | One entry per embedded file/symbol. Non-empty. |

### `header[].specs[]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `file` | string | *required* | Source filename under `srcDir`. |
| `name` | string | *required* | C symbol to generate — a valid C identifier. Yields `const char <name>[] PROGMEM` plus `<name>_length`. |
| `method` | enum | `gzip` | Encoding: `gzip` (compressed), `plaintext` (verbatim text), `binary` (raw byte array). |
| `filter` | enum | by extension | Pre-processing: `plain` (none), `css-minify`, `js-minify`, `html-minify`. Defaults from the extension (`.htm`/`.html`→`html-minify`, `.css`→`css-minify`, `.js`→`js-minify`, else `plain`); set explicitly to override (e.g. `plain` for already-minified JS). |
| `prepend` | string | `=====(` | Raw-string delimiter prefix; only meaningful with `plaintext`. |
| `append` | string | `)=====` | Raw-string delimiter suffix; only meaningful with `plaintext`. |

So the common case — serve one page, compressed and minified — needs only `file` and `name`.
`prepend`/`append` must be supplied as a pair or not at all.

## `ui[]` — contributions to a core UI bundle

Splices `.css`/`.htm`/`.js` into a WLED page **before** minification, so the assets ship
in that page's single gzipped payload — no extra endpoint, no JS in C++ literals.
CSS is inlined into `<head>`; templates and scripts into `<body>` (templates first, then
scripts). The build wraps every file it splices: each `.htm` becomes one `<template>`, and
each script is wrapped in a `WLED.module()` call that hands it the namespaced UI facade
defined in `wled00/data/um.js` in the WLED repo (bundled only when something contributes;
the module author's reference is the runtime API link at the end of this section). So
contributed files hold only their contents, never the wrapper.

Nothing is sorted: usermods land in the order their manifests reach the build, and a
usermod's own files in `sources` order. Note that `sources` order is honoured *within
each type*, not across types — the three types are spliced at different points in the
page, so a manifest listing `.js` before `.htm` still gets its markup first.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `target` | enum | *required* | Bundle to extend. Only `index` (the main UI page) is accepted today. |
| `sources` | array | *required* | Files to contribute, in load order. Non-empty. |
| `api` | int | `1` | UI extension API version the code targets. Only `1` is supported. |
| `srcDir` | string | `data` | Source folder, relative to the manifest. |
| `module` | string | usermod folder name | Module id: namespaces this contribution's templates and slots. Letters, digits, `_` and `-`, starting with a letter or digit. Two usermods claiming the same id for one `target` fail the build; set `module` explicitly when the folder name is not usable or collides. |

### `ui[].sources[]`

Either a bare filename string, or an object:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `file` | string | *required* | Source filename under `srcDir`. |
| `type` | enum | inferred from extension | How the file is spliced: `css`, `template`, or `script`. Required when the extension isn't `.css`/`.htm`/`.html`/`.js`. |

Extension → type: `.css`→`css`, `.htm`/`.html`→`template`, `.js`→`script`.

| Type | Where it goes | What the build adds |
|---|---|---|
| `css` | before `</head>` | wrapped in `<style>…</style>` |
| `template` | before `</body>` | wrapped in `<template id="um-<module>-<basename>">…</template>` |
| `script` | before `</body>`, after the templates | wrapped in `<script>WLED.module("<module>", function(WLED) {…});</script>` |

`<basename>` is the file name without its last extension (`panel.htm` → `panel`,
`panel.tpl.htm` → `panel.tpl`); letters, digits, `.`, `_` and `-` only.

## Writing a module

A contributed script holds only the body of its module — the build supplies the
`<script>` tag and the `WLED.module()` call around it:

```js
// data/example.js
// `WLED` here is this module's own view of the API -- slots, templates, events.
WLED.slot('info').appendChild(WLED.row('Hello', 'world'));
```

becomes, in the page:

```html
<script>WLED.module("example",function(WLED){
// data/example.js
...
});</script>
```

The module id comes from the manifest (`module`, or the usermod folder name). It is what
namespaces this module's slots, and what `WLED.tpl()` prepends when looking a template up
(`um-example-panel` for `WLED.tpl('panel')`).

**Each file is its own function scope.** Top-level `var`s and functions are local to the
wrapper: they are not globals, and a module's other `.js` files cannot see them either.
Anything that must be reachable by name from outside — an inline `onclick="…"` handler in
a template, or a helper shared between two of your files — has to be assigned to `window`
explicitly:

```js
function exRefresh() { WLED.send({v: true}); }
window.exRefresh = exRefresh; // called from onclick="exRefresh()" in panel.htm
```

Pick such global names to be unlikely to collide (e.g. prefix them); they share one
namespace with the core UI and every other usermod. Prefer `addEventListener` on the
cloned template where you can, which needs no global at all.

Each script is compiled as the function body it becomes, so a syntax error fails the build
and names the file, rather than shipping a script that never runs. A runtime error is
confined to that one `<script>`; everything else on the page carries on, so the symptom is
one usermod quietly missing.

## Writing markup

Each `.htm` source becomes exactly one `<template>`, so one file holds one template's
content — split markup that is cloned separately into separate files:

```html
<!-- data/panel.htm -->
<p class="labels hd">Example usermod</p>
<button class="btn btn-s ex-refresh">Refresh</button>
```

```html
<!-- data/segment.htm -->
<div class="ex-seg">Example: <span class="ex-len">?</span> LEDs</div>
```

With `module` `example`, these become `<template id="um-example-panel">` and
`<template id="um-example-segment">`, and the script clones them with `WLED.tpl('panel')`
and `WLED.tpl('segment')`. The prefix keeps them clear of the core's ids and other
usermods', which share one global namespace. `tpl()` clones the template's content, warns to
the browser console and returns an empty fragment if the name does not resolve.

The runtime side of this — `tpl()`, slots, events, helpers — is documented at
[kno.wled.ge/advanced/custom-features](https://kno.wled.ge/advanced/custom-features/#extending-the-main-web-ui).

Close your tags: an unclosed element is not an error, it swallows what follows. Since the
template is closed by the build, the damage stays inside the template's own content.

Because every source is wrapped in a tag this build supplies, a `css`, `template` or
`script` source may not contain `</style>`, `</template>` or `</script>` respectively; the
build fails rather than let it end the wrapper early.
