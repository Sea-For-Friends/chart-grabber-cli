# chart-grabber-cli: JavaScript reference for URL scripts

This page lists everything a URL script can see in `chart-grabber-cli`. It does not teach how to write a source. The
steps are in [sources-guide.md](sources-guide.md). The JSON keys are in [sources-reference.md](sources-reference.md).

Contents: [The script](#the-script) · [`tile`](#tile) · [`ctx`](#ctx) · [Return values](#return-values) ·
[`template`](#template) · [`http`](#http) · [`shared`](#shared) · [`pascal`](#pascal) · [`log`](#log) ·
[Limits](#limits-and-errors) · [What a script may not do](#what-a-script-may-not-do)

## The script

A script is JavaScript in a source file `*.source.json`. Put it in the key `script`, in one of two forms:

- `"script": { "file": "quadkey.js" }` names a file in the folder of the JSON file. The path is relative and has no `..`.
- `"script": { "code": "function getUrl(tile, ctx) { … }" }` holds the text in the JSON. Double every backslash.

The script must define one global function, `getUrl(tile, ctx)`. The program calls it once for each tile. Code outside
the function (top-level code) runs once for each download worker, before its first tile. A worker is one connection to the
server. The program also runs the top-level code once when it checks the source. A `log()` call at the top level prints twice
for one `probe`. The names `template` and `http` do not work in top-level code. They work inside `getUrl` only.

The language is ECMAScript as the Qt QJSEngine runs it. It is a classic script, not a module. Variables that you
declare at the top level belong to one worker. Another worker does not see them. Use [`shared`](#shared) to share values.

## `tile`

The first argument of `getUrl`. It describes the tile. All values are numbers.

| Name | Meaning | Example |
|---|---|---|
| `tile.x`, `tile.y` | Column and row, counted from the top left. They are the tags `{x}` and `{y}`. | `tile.x` is `2033` |
| `tile.z` | Zoom level, counted from 0. It is the tag `{z}`. | `tile.z` is `12` |
| `tile.zoom1` | Zoom level counted from 1: `tile.z + 1`. | `tile.zoom1` is `13` |
| `tile.lonLeft`, `tile.lonRight` | West and east edge in degrees. | `tile.lonLeft` is `-1.318359375` |
| `tile.latTop`, `tile.latBottom` | North and south edge in degrees. | `tile.latTop` is `50.792047…` |
| `tile.mLeft`, `tile.mTop`, `tile.mRight`, `tile.mBottom` | The same edges in metres of the source's projection. | `tile.mLeft` is `-146759.0943…` |

## `ctx`

The second argument. It is a new object for each call, except `state`.

| Name | Type | Meaning | Example |
|---|---|---|---|
| `ctx.urlBase` | string | The key `url` of the source, not changed. | `ctx.urlBase + "x.png"` |
| `ctx.version` | string | The key `version`, or the frame of a weather source. An empty string if there is none. | `ctx.version` |
| `ctx.lang` | string | The language code of the program. | `"en"` |
| `ctx.requestHeaders` | object | The request headers of the source as names and values. A line without a colon is left out. | `ctx.requestHeaders["Referer"]` |
| `ctx.lastResponseHeaders` | string | The header text of the previous answer to this worker. Empty before the first answer. | `pascal.regExprGetMatchSubStr(ctx.lastResponseHeaders, "X-Next: (\\w+)", 1)` |
| `ctx.state` | string | A text that the worker keeps from one call to the next. It starts as `""`. | `ctx.state = String(Number(ctx.state) + 1)` |

`ctx.lastResponseHeaders` names the previous answer of the same worker. Set `"maxConnections": 1` when the order matters.

To change `ctx.state`, assign text to it inside `getUrl`. A value that is not text is converted to text. If `getUrl`
throws, the state stays as it was before the call. A worker that restarts keeps `ctx.state` and [`shared`](#shared).

## Return values

`getUrl` returns one of these:

| Value | Result |
|---|---|
| A string | The URL. The request uses the headers of the source. `return ctx.urlBase + tile.x + ".png"` |
| `{ url, headers, postData }` | `url` is the URL. `headers` is an object that replaces all request headers. A non-empty `postData` makes the request a POST. `return { url: u, headers: { "X-Key": "a" } }` |
| `null`, `undefined`, `""`, or an object whose `url` is `""` | There is no tile here. The program does not ask the server. This is not an error. |
| Anything else | The tile fails with `getUrl must return a string or { url: string }`. |

For "no tile here", `probe` prints `error: Tile does not exist` and exits with 4. `download` counts the tile as `missing`.

A `headers` value that is not an object fails the tile with `getUrl: headers must be an object`.

## `template`

`template(text)` fills in a [URL template](sources-reference.md#url-template) for this tile and returns the URL as a string.
The tags `{x}`, `{y}`, `{z}`, `{q}`, `{bbox}`, `{ver}` and the others work as in the key `url`. Use it inside `getUrl` only.

```js
return template(ctx.urlBase) + "?key=" + key;
```

## `http`

`http` exists only when the source has `"allowHttp": true`. Without it the name is not defined, and the tile fails with
`http is not defined`. Use it inside `getUrl` only.

| Call | Meaning |
|---|---|
| `http.get(url)` | Makes a GET request. |
| `http.get(url, headers)` | The same, with an object of strings as request headers for this call. |
| `http.post(url, body)` | Makes a POST request. An empty `body` sends a GET request. |
| `http.post(url, body, headers)` | The same, with request headers for this call. |

Both calls return an object:

| Member | Type | Meaning |
|---|---|---|
| `status` | number | The status code of the answer. It is `0` when the request failed, and for a `file:///` address. A refused request such as HTTP 403 gives `0` too. |
| `headers` | string | The raw text of the response headers. |
| `body` | string | The answer as text. It is empty unless the request was a success. |

```js
var token = http.get("https://example.org/token").body;
```

The time of a request does not count against the [time limit](#limits-and-errors).

## `shared`

`shared` holds text that all workers of one source can read and write while the program runs.

| Call | Meaning |
|---|---|
| `shared.set(key, value)` | Stores `value` as text under `key`. `shared.set("n", 5)` stores `"5"`. |
| `shared.get(key)` | Returns the text, or `undefined` for a key that was never set. |
| `shared.locked(fn)` | Runs `fn` while no other worker is inside `shared.locked`, and returns what `fn` returns. |

Use `shared.locked` for a value that every tile needs, but that you load once. Do not call `shared.locked` inside `fn`:
the lock is not re-entrant, and the tile fails with `shared.locked is not re-entrant`. Waiting for the lock does not
count against the time limit.

```js
var key = shared.locked(function () {
  var k = shared.get("key");
  if (k === undefined) { k = http.get("https://example.org/key").body; shared.set("key", k); }
  return k;
});
```

## `pascal`

`pascal` has helpers whose result differs from the obvious JavaScript. They give the same results as the Pascal functions
of the same name, so that a script that you move from a `.zmp` keeps its URLs. The program checks the numeric arguments.
A number argument that is not a number throws `pascal.<name>: numeric argument expected`. The program converts the string
arguments with `String()`.

| Call | Result | Example |
|---|---|---|
| `pascal.round(x)` | The nearest integer. A half goes to the even one. | `pascal.round(2.5)` is `2`, `Math.round(2.5)` is `3` |
| `pascal.roundEx(x, digits)` | A string with exactly `digits` decimals and a dot. | `pascal.roundEx(2.345, 2)` is `"2.35"` |
| `pascal.div(a, b)` | The integer quotient, cut toward zero. `b` of 0 throws `Division by zero`. | `pascal.div(-7, 2)` is `-3` |
| `pascal.mod(a, b)` | The remainder. It has the sign of `a`. `b` of 0 throws `Division by zero`. | `pascal.mod(-7, 2)` is `-1` |
| `pascal.regExprGetMatchSubStr(s, re, i)` | Group `i` of the first match. `0` is the whole match. An empty string if there is no match. | `pascal.regExprGetMatchSubStr("a1", "(\\d)", 1)` is `"1"` |
| `pascal.regExprReplaceMatchSubStr(s, re, repl)` | `s` with every match replaced. `$1` in `repl` is group 1. | `pascal.regExprReplaceMatchSubStr("abc", "(b)", "[$1]")` is `"a[b]c"` |
| `pascal.random(n)` | A whole number from 0 up to but not including `n`. `n` of 0 or less gives 0. | `pascal.random(3)` is 0, 1 or 2 |
| `pascal.randomRange(a, b)` | A whole number from the smaller of `a` and `b` up to but not including the larger one. `randomRange(a, a)` is `a`. | `pascal.randomRange(5, 8)` is 5, 6 or 7 |

`div`, `mod`, `random` and `randomRange` cut their arguments to 32-bit integers. So do the `digits` of `roundEx` and the index `i`
of `regExprGetMatchSubStr`. `pascal.round` throws `pascal.round: argument out of range` for a number that is not finite or is
too large. `shared.locked(x)` with an `x` that is not a function throws `shared.locked: function expected`.

The two regular-expression calls use the pattern engine of the Pascal functions, not the JavaScript one. In a pattern,
`.` matches a line break, and `\s`, `\w` and `\b` match ASCII only. A bad pattern throws an error. `Math.random()` uses the same
random generator as `pascal.random`.

## `log`

`log(text)` takes one text. The program writes it as a debug line of the category `cg.maptype`, prefixed `script:`. The command
line program has no log handler of its own, so Qt decides where the line goes:

- On a terminal, or with `QT_FORCE_STDERR_LOGGING=1`, the line is on standard error: `cg.maptype: script: tile 2033,1375`.
- When standard error is a pipe or a file, Qt sends the line to the systemd journal and not to standard error.

```js
log("tile " + tile.x + "," + tile.y);
```

## Limits and errors

- One call of `getUrl` may run for 5 seconds. A longer call stops. The tile fails with `script time limit exceeded`. Time
  spent in `http` and in the wait for `shared.locked` does not count.
- A script that throws fails that tile with the error text and `at line N`. `ctx.state` stays as it was.
- A script with a syntax error, no `getUrl`, or an error in its top-level code switches downloads off for the whole
  source. `sources` shows the reason in the last column instead of `ok`. `probe` prints `skipped: ` and the same text, for
  example `skipped: the download subsystem of this map is disabled: function getUrl(tile, ctx) is not defined`.
  `download` refuses to start.

## What a script may not do

These limits cannot be switched off:

- A script has no file access. There is no `require`, `fetch`, `XMLHttpRequest`, `console`, `process` or
  `setTimeout`. Each of them is `undefined`.
- `http.get` with a `file:///` address returns status `0` and an empty body. The program prints one warning on the same path as
  `log`: `cg.maptype: script file reads are disabled (http file:///etc/hostname )`. Only `http` and `https` addresses work.
- The names `template`, `log`, `shared`, `http` and `pascal` are read-only. An assignment to one of them has no effect. In a
  script that starts with `'use strict';` it throws a `TypeError`, and `probe` shows `error: Type error at line N`.
- `http` is absent unless the source sets `"allowHttp": true`.
- A call that runs longer than 5 seconds is stopped.
