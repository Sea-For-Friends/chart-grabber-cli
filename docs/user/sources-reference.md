# chart-grabber-cli: reference for `*.source.json` files

This page lists the keys of a source file, the tags of the URL template, the snapshot keys of weather sources and the
error messages. It does not teach. The steps are in [sources-guide.md](sources-guide.md). The script API is in
[sources-javascript-reference.md](sources-javascript-reference.md). A `.zmp` folder from SAS.Planet is in
[sources-guide-zmp.md](sources-guide-zmp.md).

Contents: [Where the program looks](#where-the-program-looks) · [Keys](#keys) · [URL template](#url-template) ·
[Warning keys](#warning-keys) · [Snapshot keys](#snapshot-keys) · [Troubleshooting](#troubleshooting)

## Where the program looks

`--maps` names a folder. The program finds every file whose name ends in `.source.json` (any letter case). It also finds every
folder whose name ends in `.zmp`. It looks up to six levels below the folder. Folders whose name starts with a dot are skipped. You can repeat
`--maps`. When two sources have one GUID, the later folder wins and the program says so. Two files with one GUID in one
folder: the second is skipped with a warning.

A source file is one JSON object. The file is UTF-8, with or without a byte-order mark, and has no comments. A missing required key or a value of the wrong type stops that file from loading. The message names the key. A key that is not in the tables below is skipped: the file loads, and the program prints one warning that names every skipped key, such as `warning: Skipped unknown key "bounds" in map solent.source.json`. So a file written for a later version of the program loads in this one. The same holds for the members of `snapshot`, `crop` and `script`. A key that differs from a known key only in letter case, such as `maxzoom` for `maxZoom`, is a typo: it stops the file with `"maxzoom": unknown key; the key is spelt "maxZoom"`.

Text that depends on the language is a string, or an object with the default under the empty key:
`{ "": "Bing - Satellite", "ru": "Bing - Спутник" }`. The program runs in English. It reads `""` and `"en"` (`"en"` wins) and
ignores the other codes.

## Keys

"Required" means the file does not load without the key.

### Identity

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `format` | integer | yes | | Must be `1`. |
| `guid` | string | yes | | Identifies the source. Braces and 8-4-4-4-12 hex digits, any case. An all-zero GUID skips the source with `Empty GUID`. An empty or malformed GUID stops the file with `"guid": must be a GUID in braces {8-4-4-4-12}`. |
| `name` | text | yes | | The name `sources` shows and `--source` accepts. |
| `group` | text | no | empty | The group. It is field 9 of `sources --format=tsv`. `\` separates levels. |
| `layer` | true/false | no | `false` | `true` makes the source a transparent layer for `--overlay`. `sources` shows `layer` in the `kind` column. |
| `version` | string | no | empty | The value of `{ver}` in the URL and of `ctx.version` in a script. |
| `license` | text | no | empty | The credit line. It goes into the chart file as its attribution (`--attribution` replaces it). It is field 12 of the TSV listing. |
| `sortIndex` | integer | no | -1 | Read and not used: `sources` sorts by name. |
| `layerZOrder` | integer | no | 0 | Read and not used. |

### URL and requests

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `url` | string | yes, unless there is a script | empty | The [URL template](#url-template), or the start of the URL for a script. |
| `servers` | list of strings | no | empty | The values of `{s}`. The program picks one and keeps it for the run. |
| `headers` | object of strings | no | empty | Headers sent with every request: `{ "Referer": "https://example.org/" }`. A script can replace them. |
| `allowHttp` | true/false | no | `false` | `true` lets a script make its own requests with `http`. |
| `maxConnections` | integer | no | 4 | Connections to the server at one time, 1 to 64. `--threads` is lowered to this number for the source, with a warning. |
| `sleepMs` | integer | no | 0 | Wait this many milliseconds after each request of a connection. 700 with one connection is about 85 requests a minute. |
| `script` | object | no | | `{ "file": "name.js" }` or `{ "code": "…" }`. See [sources-javascript-reference.md](sources-javascript-reference.md). |

### What the server answers

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `contentType` | string | yes | | The types the server may answer with, separated by commas or semicolons. Write it without quotes. A tile of another type fails with `bad content type`. |
| `ext` | string | yes | | The extension of a tile in the cache, with the dot. Converted to lower case. |
| `defaultContentType` | string | no | `image/jpg` | The type to assume when the server names none. |
| `ignoreContentType` | true/false | no | `false` | `true` accepts any type and uses `defaultContentType`. |
| `detectContentType` | true/false | no | `false` | `true` works out the type from the first bytes of the tile. Use it when a server names the type wrongly. |
| `contentTypeSubst` | object of strings | no | empty | Rewrites types that a server gets wrong: `{ "image/png8bit": "image/png" }`. It is not empty and has no empty key. |
| `emptyTiles` | list of base64 strings | no | empty | Pictures the server sends for "no tile here". Each string is one picture. A downloaded tile that equals one of them byte for byte counts as missing and is not stored. |

PNG, JPEG and WebP tiles can be put into a chart.

### Projection

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `epsg` | integer | no | 3857 | 3857 (Web Mercator, the usual one), 3785 (an old name of 3857), 3395 (Mercator on the WGS 84 ellipsoid) or 4326 (latitude and longitude). A chart can be made only from 3857. |

### Cache

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `nameInCache` | string | yes | | The source's directory in the tile cache. Letters, digits, `_`, `-` and `.` only. Two sources with one name share their tiles. |
| `cacheType` | integer | no | 0 | The way tiles are stored. Only `71` (SQLite) is accepted. A weather source needs it. |

### Cropping

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `crop` | object `left`, `top`, `right`, `bottom` | no | none | A crop rectangle. The program does not crop. A source with a crop switched on is refused at download with `has crop or cut after download switched on; this is not supported`. All four 0 means no crop. |

### Warnings and limits

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `termsOfUseWarning` | string | no | empty | An address that the program prints. See [Warning keys](#warning-keys). |
| `navigationWarning` | true/false | no | `false` | `true` prints a "not for navigation" notice. |
| `maxZoom` | integer 0 to 23 | no | none | The highest zoom level, counted from 0. For a higher level the program skips the source with a warning. If every chosen level is higher, the job is refused. |
| `snapshot` | object | no | none | Makes a weather source. See [Snapshot keys](#snapshot-keys). |

### Keys that exist only in a `.zmp`

A `.source.json` file has no name for the other keys of `params.txt`. The table in
[sources-guide.md](sources-guide.md#8-when-you-need-a-zmp-folder) lists the ones that matter.

## URL template

`url` is a template. Each part in braces is replaced for each tile and the rest is copied. Names in braces are not
case-sensitive. A brace that does not belong to a known tag stays in the URL as it is.

| Tag | Becomes |
|---|---|
| `{x}`, `{y}` | The column and row of the tile, counted from the top left. |
| `{-y}` | The row counted from the bottom: `2^z - 1 - y`. For TMS servers. |
| `{z}` | The zoom level, counted from 0. |
| `{q}` | The quadkey of the tile. Empty at level 0. |
| `{s}` | One of the names in `servers`. |
| `{a,b,c}` | A tag with commas is a list of server names written in place. The program picks one. |
| `{bbox}` | `west,south,east,north` of the tile in the source's projection: metres for 3857, degrees for 4326. Eight decimals. |
| `{ver}` | The `version` of the source, or the frame of a weather source. |
| `{lang}` | The language code of the program. |
| `{timestamp}` | The time in milliseconds since 1970. |
| `{sas_path}` | `z<zoom+1>/<x div 1024>/x<x>/<y div 1024>/y<y>`, the path format of the SAS.Planet cache. |
| `{z+1}`, `{x*2}`, `{y/2}` | A calculation on `x`, `y` or `z` with whole numbers: `+`, `-`, `*`, `/`. `*` and `/` come first, then left to right. No brackets and no spaces. `/` drops the fraction. A calculation that cannot be done gives an empty string. |

## Warning keys

`termsOfUseWarning` and `navigationWarning` make the program print a warning on standard error. The messages and an example are in
[sources-guide.md](sources-guide.md#5-warn-about-terms-of-use-and-navigation). Neither warning stops a download.

## Snapshot keys

A weather source takes the newest picture that the provider has: one frame. It asks an index once for each `download` or `run`.
The frame becomes `{ver}` and part of the cache key, so a later run gets a newer picture. A snapshot source must have
`"cacheType": 71`. A wrong combination of the members refuses the source and says why.

The key `snapshot` is an object. `index` and `type` are required. The others are read only when `index` is set.

| Member | Type | Meaning |
|---|---|---|
| `index` | URL | An `http` or `https` address of the index. |
| `type` | string | How to read the index. See below. |
| `item` | string | For `json-last`, the path of the list in the JSON, such as `radar.past`. For `wms-default`, the layer name. For `wmts-default`, the layer identifier from the capabilities document. Empty for `wmts-domain` and `none-refetch`. |
| `pick` | `default` or `nearest-now` | For `wms-default` and `wmts-default` only. `default` takes the default time of the layer. A forecast layer such as RTOFS may default to its last forecast hour. `nearest-now` takes the frame of the time dimension nearest to the moment of the run. A tie goes to the earlier frame. The frame is not later than now plus one step of the dimension. If the layer has no such frame, or lists no readable times, the download stops with an error. `--time` still wins when given. |
| `timeField` | string | For `json-last` only. The member of the last entry that holds the time. Default `time`. |
| `versionField` | string | For `json-last` only. The member whose value becomes `{ver}`. Default: the time field. |

The values of `type`:

| Value | The index is |
|---|---|
| `json-last` | A JSON document. The last entry of a list is the newest frame. |
| `wms-default` | The capabilities of a WMS layer. The default time is the frame. |
| `wmts-default` | The capabilities of a WMTS layer. The default time is the frame. This is the only type where `--time` picks another frame (`cli-guide.md`, section 13). The tile URL carries it, for example `…/{z}/{x}/{y}.png?TIME={ver}`. |
| `wmts-domain` | The capabilities of a WMTS layer. The frame comes from the time domain. |
| `none-refetch` | Nothing. Use it for a layer without a time dimension, for example the NOAA nowCOAST tropical cyclones. The program asks nothing of the index address. The moment of the run is the frame, so every download takes fresh tiles. The older picture is removed like an older frame. Give the service address as `index`. The URL needs no `{ver}`. |

## Troubleshooting

The messages for a skipped key, a wrong encoding, a duplicate GUID and a source that is not listed are in
[sources-guide.md](sources-guide.md#4-test-and-fix-a-source), with their output. The `.zmp` messages are in
[sources-guide-zmp.md](sources-guide-zmp.md#troubleshooting).

**`warning: Skipped unknown key "extension" in map misspelt.source.json`**
The source loaded, but the program does not read this key. A misspelt key: fix its name (here `ext`). A key from a later version of the program: update the program, or ignore the warning.

**`warning: There is an error "guid": must be a GUID in braces {8-4-4-4-12} in map g.source.json`**
The `guid` value is not a GUID. Make one with `uuidgen`. In a `.zmp` the same error reads `Empty GUID`.

**`bad content type: Unexpected content type image/png image/png`** (in `probe`, exit 4. In a download the tile is `missing`.)
The server answered with a type that `contentType` does not list. The message gives the type received. Fix `contentType` and
`ext`. When the server names the type wrongly, set `detectContentType` or `ignoreContentType` to `true`.

**`not exists: HTTP 404 Not Found`** (in `probe`, exit 4)
The server has no tile at that place. The URL may be wrong, or the point may lie outside the map. Check the URL on the test
server, then try a point that the map covers.

**`load error: Unknown status code 403`** (in `probe`)
The server refuses the request. Add `Referer` or `User-Agent` to `headers`. The program retries one 403 with curl's
`User-Agent` by itself.

**`error: Tile does not exist`** (in `probe`, exit 4)
The script returned an empty value for this tile. See [Return values](sources-javascript-reference.md#return-values).

**`error: script time limit exceeded`**, **`error: http is not defined at line 5`**
See [Limits and errors](sources-javascript-reference.md#limits-and-errors) and [`http`](sources-javascript-reference.md#http).

**`skipped: the download subsystem of this map is disabled: …`**
The script has a syntax error, no `getUrl`, or an error in its top-level code. The text after the colon names the cause.

**Tiles do not change after a fix.**
`download` does not download tiles that are already in the cache. Give it a new `--cache`, or remove the source's directory from
the old one (`cli-guide.md`, section 9).
