# chart-grabber-cli: map sources, from use to your own

A map source tells `chart-grabber-cli` where the tiles of a map are on the internet. This guide goes from the simple to the
hard. First you use sources that exist. Then you write one in a JSON file. Last you add a JavaScript function and make a
source for a real map. It does not list every key and every command.

| You want | Read |
|---|---|
| The commands in general | [cli-guide.md](cli-guide.md) |
| This path, step by step | this guide |
| Every key, tag and error message of a source file | [sources-reference.md](sources-reference.md) |
| Every name a URL script sees | [sources-javascript-reference.md](sources-javascript-reference.md) |
| A source folder written for SAS.Planet (`.zmp`) | [sources-guide-zmp.md](sources-guide-zmp.md) |

Contents: [Set up](#set-up) · [1. Use ready sources](#1-use-ready-sources) · [2. Write a simple source](#2-write-a-simple-source) ·
[3. A WMS server, headers and keys](#3-a-wms-server-headers-and-keys) · [4. Test and fix a source](#4-test-and-fix-a-source) ·
[5. Warn about terms of use and navigation](#5-warn-about-terms-of-use-and-navigation) ·
[6. A weather source](#6-a-weather-source) · [7. Build the URL with JavaScript](#7-build-the-url-with-javascript) ·
[8. When you need a `.zmp` folder](#8-when-you-need-a-zmp-folder) · [9. A real map from start to chart](#9-a-real-map-from-start-to-chart)

## Set up

The example files are not in the Debian package or the Windows zip. Get them from the repository, in the folder
[`docs/user/examples/sources`](https://github.com/Sea-For-Friends/chart-grabber-cli/tree/HEAD/docs/user/examples/sources).
Copy that folder to your computer and work inside the copy:

```
$ cp -r docs/user/examples/sources ~/source-guide
$ cd ~/source-guide
$ ls
broken  lag  my-sources  sea-sources  sea-sources-js  tileserver.py  warn-sources
```

Sections 1 to 8 use a small test server on your own machine. It answers every request with a grey picture. It prints the
path that it was asked for. Nothing goes to the internet, and no real server gets load. It needs `python3`. Start it in a
second terminal and leave it running:

```
$ python3 tileserver.py
frames: 2026-11-28T09:50:00Z and 2026-11-28T10:00:00Z
```

The first line names two weather frames. Section 6 uses them. The path that the test server prints is the surest way to see
the URL that your source builds. Section 9 uses a real server.

Every source needs a GUID. A GUID is an identifier that no other source has. Make one with `uuidgen`:

```
$ echo "{$(uuidgen | tr a-f A-F)}"
{794FB3CC-B0D9-4A4E-8681-F3845DF8BCC5}
```

The example files carry fixed GUIDs. Replace them with your own before you add a file to a folder that holds other sources.

## 1. Use ready sources

A source is a single file whose name ends in `.source.json`. A source that was written for SAS.Planet is a folder whose name
ends in `.zmp` ([sources-guide-zmp.md](sources-guide-zmp.md)). To use sources, put the files in a folder and give that folder
to `--maps`. The program finds them anywhere below it, up to six folders deep. Folders whose name starts with a dot are skipped.
You can repeat `--maps`. For the same GUID, the later folder wins.

In OpenCPN, with the Chart Grabber plugin, put your sources in the folder `Charts/Chart sources` in your home folder. Choose
another folder in the plugin's Preferences, row "Chart sources". The plugin reads it after the sources that come with it.
Then open "New chart". The source is in the menu named by its `group`. Pick a small area and a low detail first. OpenCPN 5.10.2
may hide a new chart until you click it in the chart bar. MBTiles charts need OpenGL.

List the sources. A file that the program could not use is named in a warning above the table, and it is missing from the
list. The column `verdict` says `ok` when a chart can be made from the source:

```
$ chart-grabber-cli sources --maps=my-sources
                                  GUID  kind                                 name  content type  EPSG  cache  verdict
{7E1D0A00-3C5B-4F21-9A60-000000000007}   map         Tutorial frames (JSON index)     image/png  3857     71       ok
{7E1D0A00-3C5B-4F21-9A60-000000000004}   map                Tutorial quadkey (JS)     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-000000000003}   map            Tutorial quadkey (Pascal)     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-00000000000E}   map      Tutorial sea temperature (JSON)     image/png  3857     71       ok
{7E1D0A00-3C5B-4F21-9A60-000000000006}   map  Tutorial sea temperature (WMS, now)     image/png  3857     71       ok
{7E1D0A00-3C5B-4F21-9A60-00000000000B}   map                  Tutorial token (JS)     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-000000000005}   map                         Tutorial WMS     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-000000000001}   map                         Tutorial XYZ     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-000000000002}   map                  Tutorial XYZ (JSON)     image/png  3857      0       ok
```

`--filter=TEXT` keeps the sources whose name contains the text. Ask the server for one tile. `--at` is the longitude and
latitude of the tile. `--probe-zoom` is its zoom level, counted from 0. A tile is a 256 × 256 pixel picture.

```
$ chart-grabber-cli probe --maps=my-sources --filter="XYZ (JSON)" --at=-1.29,50.76 --probe-zoom=12
                                  GUID                 name            result
{7E1D0A00-3C5B-4F21-9A60-000000000002}  Tutorial XYZ (JSON)  ok 400 image/png
```

`ok` is followed by the size of the tile in bytes and its type. A failure prints the reason, and the exit code is 4.
`probe` does not read the cache. It asks the server every time.

`estimate` counts the tiles and the bytes without the network. The sizes are a guess ("assumed") until the cache holds real
tiles. Use your own `--cache` directory while you test, so that a wrong tile does not stay in your real cache:

```
$ chart-grabber-cli estimate --maps=my-sources --cache=test-cache --source="Tutorial XYZ (JSON)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12-14
Tutorial XYZ (JSON)
 zoom  z+1  tiles  bbox  present  marked missing          to download
   12   13      1     1     0.0%            0.0%   ~20.0 KB (assumed)
   13   14      2     2     0.0%            0.0%   ~40.0 KB (assumed)
   14   15      4     4     0.0%            0.0%   ~80.0 KB (assumed)
total           7     7                           ~140.0 KB (assumed)
```

Each zoom level has four times the tiles of the one before. `run` downloads the tiles and writes a chart file in the MBTiles
format, which OpenCPN reads. The directory given to `--out` must exist.

```
$ mkdir charts
$ chart-grabber-cli run --maps=my-sources --cache=test-cache --source="Tutorial XYZ (JSON)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12-14 --out=charts/
…
Tutorial XYZ (JSON)  z14  7/7 (100%)  downloaded 7 tiles 2.7 KB  left ~0.0 KB ~00:00:00
Tutorial XYZ (JSON)
 zoom  tiles  present  marked missing  missing    size
   12      1        1               0        0  0.4 KB
   13      2        2               0        0  0.8 KB
   14      4        4               0        0  1.6 KB
total      7        7               0        0  2.7 KB
Tutorial XYZ (JSON)  export  100%
written: …/charts/xyz-json.mbtiles  7 tiles  20.0 KB
```

`missing` is the number of tiles that the server did not deliver. After a good test it is 0. The chart file is named after
the source's file. `download` makes the same download without the chart file.

Some providers do not allow bulk or offline download. Whether yours does is for you to find out. You are responsible for what
you download. A source can carry a notice for this. Section 5 shows it.

## 2. Write a simple source

Most tile servers answer a URL with the zoom level, the column and the row in it. This is called an XYZ server. Here is a
source for one, `my-sources/xyz-json.source.json`:

```json
{
  "format": 1,
  "guid": "{7E1D0A00-3C5B-4F21-9A60-000000000002}",
  "name": "Tutorial XYZ (JSON)",
  "group": "Tutorial",
  "url": "http://127.0.0.1:8765/xyz/{z}/{x}/{y}.png",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Tutorial_XYZ_JSON",
  "license": "Test tiles, no real map data"
}
```

What the keys do:

- `format` is always `1`.
- `guid` identifies the source. Without a valid one the source is skipped.
- `name` is what `sources` shows and what you give to `--source`.
- `group` is the menu name that the plugin shows. You can leave it out.
- `url` is the URL of one tile. `{z}`, `{x}` and `{y}` stand for the zoom level (counted from 0), the column and the row. The
  other tags are in the [URL template](sources-reference.md#url-template).
- `contentType` is the picture type that the server must answer with. `ext` is the file extension of a tile in the cache.
- `nameInCache` is the name of the source's directory in the tile cache. Two sources with one name share their tiles.
- `license` is the credit line. It goes into the chart file as its attribution.

To use the source, run `sources` and `probe` as in section 1. The test server receives the path `/xyz/12/2033/1375.png`.
Replace `url` with the address of a real server when you are ready. Section 9 does that.

## 3. A WMS server, headers and keys

A WMS server draws a picture of any rectangle that you name. The URL carries the rectangle as `bbox`. The tag `{bbox}`
becomes `west,south,east,north` of the tile. The unit is metres for the usual projection (EPSG:3857), which is what a chart
needs. Here is `my-sources/wms.source.json`:

```json
{
  "format": 1,
  "guid": "{7E1D0A00-3C5B-4F21-9A60-000000000005}",
  "name": "Tutorial WMS",
  "group": "Tutorial",
  "url": "http://127.0.0.1:8765/wms?service=WMS&version=1.3.0&request=GetMap&layers=depth&styles=&crs=EPSG:3857&bbox={bbox}&width=256&height=256&format=image/png",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Tutorial_WMS"
}
```

The URL must ask for a 256 × 256 picture in EPSG:3857. Use `crs=EPSG:3857` for WMS 1.3.0 and `srs=EPSG:3857` for WMS 1.1.1.
`sources` lists a JPEG source as `image/jpg`. That is the same type as `image/jpeg`.

```
$ chart-grabber-cli probe --maps=my-sources --filter="Tutorial WMS" --at=-1.29,50.76 --probe-zoom=12
                                  GUID          name            result
{7E1D0A00-3C5B-4F21-9A60-000000000005}  Tutorial WMS  ok 400 image/png
```

The test server received `…&bbox=-146759.09430754,6574807.42497772,-136975.15468704,6584591.36459822&width=256&height=256…`.

**Several host names.** A server with several host names for the same tiles uses `{s}` and the key `"servers": ["a", "b", "c"]`.
You can also write the names in place: `https://{a,b,c}.tile.example.org/{z}/{x}/{y}.png`. The program picks one and keeps it for the run.

**Headers.** A server that wants request headers gets them in the key `headers`:

```json
"headers": { "Referer": "https://example.org/", "User-Agent": "my-charts" }
```

Some servers refuse a request that has no `Referer`, or that has the `User-Agent` of a browser. `probe` shows the status.
The program retries a 403 once with the `User-Agent` of curl. A server that wants a `Referer` or a certain `User-Agent` needs
the `headers` line. Use a `Referer` that the provider expects and a `User-Agent` that names your program. `download` prints
`warning: the server refused 3 of 120 requested tiles: HTTP 403` when some tiles are refused. When every tile is refused, it
prints `error: the server refused all 48 requested tiles: HTTP 403` and ends with exit code 4.

```
$ chart-grabber-cli probe --maps=broken/forbidden --at=-1.29,50.76 --probe-zoom=12
                                  GUID                     name                               result
{7E1D0A00-3C5B-4F21-9A60-000000000023}          Needs a Referer  load error: Unknown status code 403
{7E1D0A00-3C5B-4F21-9A60-000000000024}  Needs a Referer (fixed)                     ok 400 image/png
```

**Keys of your own.** A server that needs an account key has the word `KEY` where your key goes. The program cannot tell that
`KEY` is a placeholder. It asks the server, and the server refuses. The status depends on the server (401, 403 or 400):

```
$ chart-grabber-cli probe --maps=broken/key-placeholder --at=-1.29,50.76 --probe-zoom=12
                                  GUID          name                               result
{7E1D0A00-3C5B-4F21-9A60-000000000026}  Keyed server  load error: Unknown status code 401
```

Replace `KEY` in the file with your own key. Do not share the file with your key in it.

## 4. Test and fix a source

Test in three steps, from the cheapest. Each step tells you what the one before could not.

**Step 1: is the file loaded?** `sources` lists every source that it understood. Section 1 shows the table. A file that
the program cannot use is named in a warning. Each message below comes from a file in the folder `broken`.

A key that the program does not know (here `extension`, a misspelt `ext`) is skipped. The file loads, the source is listed, and
one warning names the skipped key:

```
$ chart-grabber-cli sources --maps=broken/unknown-key
warning: Skipped unknown key "extension" in map misspelt.source.json
                                  GUID  kind          name  content type  EPSG  cache  verdict
{7E1D0A00-3C5B-4F21-9A60-000000000025}   map  Misspelt key     image/png  3857      0       ok
```

The exit code is 0. The program did not read `extension`, so fix the name: a source with a misspelt required key is refused
with `"ext": missing required key`. A key that differs from a known key only in letter case, such as `maxzoom` for `maxZoom`,
stops the file: `"maxzoom": unknown key; the key is spelt "maxZoom"`. A value of the wrong type says `must be a string` or the like.

Two files with one GUID: one stays, one is left out, and a warning names both files. The program does not stop. Give each file
its own GUID.

```
$ chart-grabber-cli sources --maps=broken/dup-guid
warning: Files first.source.json and …/broken/dup-guid/second.source.json have the same GUID
                                  GUID  kind   name  content type  EPSG  cache  verdict
{7E1D0A00-3C5B-4F21-9A60-000000000011}   map  First     image/png  3857      0       ok
```

A `.source.json` file must be UTF-8. A file in another encoding is refused:

```
$ chart-grabber-cli sources --maps=broken/encoding-json
warning: There is an error invalid UTF8 string in map latin1.source.json
error: no map source loaded from …/broken/encoding-json: Unable to load map(s)! Aborting...
```

Save the file again as UTF-8. A source more than six folders below `--maps`, or inside a folder whose name starts with a dot,
is not found. The program prints nothing. The source is just not in the list. The folder `broken/deep` has a source at six
folders, one at seven and one in `.hidden`:

```
$ chart-grabber-cli sources --maps=broken/deep
                                  GUID  kind        name  content type  EPSG  cache  verdict
{7E1D0A00-3C5B-4F21-9A60-000000000015}   map  Six levels     image/png  3857      0       ok
```

If a source is missing and there is no warning, look for these two causes first. Check also that `--maps` points at the right folder.

**Step 2: does the server answer?** Use `probe`, as in section 1. A URL without `{z}`, `{x}` and `{y}` is not an error.
Every tile comes from the same address, so the whole chart repeats one picture, and `probe` says `ok`:

```
$ chart-grabber-cli probe --maps=broken/no-tags --at=-1.29,50.76 --probe-zoom=12
                                  GUID     name            result
{7E1D0A00-3C5B-4F21-9A60-000000000018}  No tags  ok 400 image/png
```

The sign is on the test server. It receives `/xyz/tile.png` for every tile. When a failure does not name the URL, point `url`
at the test server for a moment and read the path that it receives.

**Step 3: does a download work?** Download a few tiles with `download` and a cache directory of its own (section 1 shows
the output). When you change the URL or the script, remove the test cache (`rm -r test-cache`) or use another `--cache`. A
tile that is already in the cache is not downloaded again, so the old tiles would hide your change.

If the download looks right, make a chart of the same area with `run`.

## 5. Warn about terms of use and navigation

Two optional keys make the program print a warning on standard error. The warnings change nothing else. The download goes on.

`termsOfUseWarning` is an address. It marks a source whose provider may not allow offline use. The program prints it whenever
`sources` lists the source, and at the start of `download`, `run` and `resume`. `navigationWarning` set to `true` marks a
source that shows depths or other chart data that is not an official nautical chart. `download`, `run` and `resume` print a
notice before the first tile, once for each such source. `-q` does not hide it. `sources` and `export` do not print it.

The folder `warn-sources` has `depth-json.source.json` with both keys (and a `.zmp` version of the same source):

```
$ chart-grabber-cli download --maps=warn-sources --cache=test-cache --source="Tutorial depth (JSON)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12
Tutorial depth (JSON)
 zoom  z+1  tiles  bbox  present  marked missing         to download
   12   13      1     1     0.0%            0.0%  ~20.0 KB (assumed)
total           1     1                           ~20.0 KB (assumed)
warning: "Tutorial depth (JSON)": the provider's terms of use may not allow downloading tiles for offline use. Read https://example.org/terms before downloading; you are responsible for complying.
warning: "Tutorial depth (JSON)": not for navigation. This source is not an official nautical chart; do not use it to navigate.
Tutorial depth (JSON)  z12  1/1 (100%)  downloaded 1 tiles 0.4 KB  left ~0.0 KB ~00:00:00
…
```

The OpenCPN plugin shows a "Not for navigation" note for such a source.

## 6. A weather source

Weather changes. A snapshot source takes the newest picture that the provider has, one frame, and keeps it. A later run gets
a newer frame. The source names an index. An index is a document at the provider that says which frame is newest. The
program reads it once for each download. The frame becomes `{ver}` in the tile URL and part of the cache key. A snapshot
source must use `"cacheType": 71`. The members of `snapshot` are in the [reference](sources-reference.md#snapshot-keys).

**An index in JSON.** The provider lists its frames in a JSON document. The last entry is the newest. The test server serves one:

```
$ curl -s http://127.0.0.1:8765/frames.json
{"frames": [{"time": "2026-11-28T09:50:00Z"}, {"time": "2026-11-28T10:00:00Z"}]}
```

`my-sources/frames.source.json` says: read the list `frames`, take its last entry, use its `time`:

```json
{
  "format": 1,
  "guid": "{7E1D0A00-3C5B-4F21-9A60-000000000007}",
  "name": "Tutorial frames (JSON index)",
  "group": "Tutorial",
  "url": "http://127.0.0.1:8765/frames/{ver}/{z}/{x}/{y}.png",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Tutorial_Frames",
  "cacheType": 71,
  "snapshot": {
    "index": "http://127.0.0.1:8765/frames.json",
    "type": "json-last",
    "item": "frames"
  }
}
```

`sources --format=tsv` shows `snapshot` in the field `refresh` (the eleventh) instead of `static`. `estimate` does not ask the
provider. `download` does, and prints the frame after the source name:

```
$ chart-grabber-cli sources --maps=my-sources --filter=frames --format=tsv
source	{7E1D0A00-3C5B-4F21-9A60-000000000007}	map	Tutorial frames (JSON index)	image/png	3857	71	ok	frames.source.json	Tutorial	user	snapshot			0
$ chart-grabber-cli estimate --maps=my-sources --cache=snap-cache --source="Tutorial frames (JSON index)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12
Tutorial frames (JSON index)
snapshot: taken when downloading
 zoom  z+1  tiles  bbox  present  marked missing         to download
   12   13      1     1     0.0%            0.0%  ~20.0 KB (assumed)
total           1     1                           ~20.0 KB (assumed)
$ chart-grabber-cli download --maps=my-sources --cache=snap-cache --source="Tutorial frames (JSON index)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12
Tutorial frames (JSON index)
snapshot 2026-11-28 10:00 UTC
 zoom  z+1  tiles  bbox  present  marked missing         to download
   12   13      1     1     0.0%            0.0%  ~20.0 KB (assumed)
total           1     1                           ~20.0 KB (assumed)
Tutorial frames (JSON index)  z12  1/1 (100%)  downloaded 1 tiles 0.4 KB  left ~0.0 KB ~00:00:00
…
```

The test server received `/frames.json` and then `/frames/2026-11-28T10:00:00Z/12/2033/1375.png`. The newest frame is in
the tile path.

**An index in WMS.** A WMS 1.3.0 server lists the times of a layer in its capabilities document, with one default. The
test server's layer `sea-temp` has hourly frames from two days ago to a day ahead, as a forecast layer has. Its default is at
the far end. `"pick": "nearest-now"` takes the frame nearest to the moment of the run instead. `my-sources/sea-temp.source.json`:

```json
{
  "format": 1,
  "guid": "{7E1D0A00-3C5B-4F21-9A60-00000000000E}",
  "name": "Tutorial sea temperature (JSON)",
  "group": "Tutorial",
  "url": "http://127.0.0.1:8765/wms?service=WMS&version=1.3.0&request=GetMap&layers=sea-temp&styles=&crs=EPSG:3857&bbox={bbox}&width=256&height=256&format=image/png&time={ver}",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Tutorial_SeaTemp_JSON",
  "cacheType": 71,
  "snapshot": {
    "index": "http://127.0.0.1:8765/caps.xml",
    "type": "wms-default",
    "item": "sea-temp",
    "pick": "nearest-now"
  }
}
```

`item` is the layer name. `{ver}` is the frame, passed to the server as `time=`.

```
$ chart-grabber-cli download --maps=my-sources --cache=snap-cache --source="Tutorial sea temperature (JSON)" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12
Tutorial sea temperature (JSON)
snapshot 2026-11-28 10:00 UTC
…
```

**A frame that is not ready.** A provider often lists a new frame before it serves its tiles. If the newest frame is less
than 60 minutes old and none of its tiles is served, the program takes the frame before it. It says so on standard error.
In the folder `lag`, the newest frame answers 404:

```
$ chart-grabber-cli download --maps=lag --cache=lag-cache --source="Tutorial lagging frames" --bbox=-1.30,50.76,-1.28,50.77 --zooms=12
…
warning: the newest frame 2026-11-28 10:00 UTC of "Tutorial lagging frames" is not served yet; using the previous frame 2026-11-28 09:50 UTC
…
```

The step back happens only while the newest frame is under an hour old. If no warning appears, stop the test server and start
it again. The index types `wmts-default`, `wmts-domain` and `none-refetch` and the option `--time` are in the reference and in
[cli-guide.md](cli-guide.md#13-weather-the-current-picture).

## 7. Build the URL with JavaScript

Some servers want a URL that a template cannot write. For this a source carries a JavaScript function. The program calls it
once for each tile. It returns the URL. The function is in a file next to the JSON, or inside the JSON.

This example builds a quadkey. A quadkey is the tile's column and row folded into one string of digits, such as `031313132223`.
The template tag `{q}` makes the same string. The example is here to show how a script works. `my-sources/quadkey-js.js`:

```js
function getUrl(tile, ctx) {
  var q = "";
  for (var i = tile.z; i > 0; i--) {
    var mask = 1 << (i - 1);
    q += ((tile.x & mask) ? 1 : 0) + ((tile.y & mask) ? 2 : 0);
  }
  return ctx.urlBase + q + ".png";
}
```

`my-sources/quadkey-js.source.json` names the file in the key `script`:

```json
{
  "format": 1,
  "guid": "{7E1D0A00-3C5B-4F21-9A60-000000000004}",
  "name": "Tutorial quadkey (JS)",
  "group": "Tutorial",
  "url": "http://127.0.0.1:8765/quad/",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Tutorial_Quadkey_JS",
  "script": { "file": "quadkey-js.js" }
}
```

`tile.z` is the zoom level, counted from 0, like `{z}`. `tile.x` and `tile.y` are the column and the row. `ctx.urlBase` is the
`url` of the source. `getUrl` returns the URL as a string, or `""` for "no tile here". Every name that a script sees is in the
[JavaScript reference](sources-javascript-reference.md). The tile at 1.29° W, 50.76° N and zoom level 12 is column 2033, row 1375:

```
$ chart-grabber-cli probe --maps=my-sources --filter="quadkey (JS)" --at=-1.29,50.76 --probe-zoom=12
                                  GUID                   name            result
{7E1D0A00-3C5B-4F21-9A60-000000000004}  Tutorial quadkey (JS)  ok 400 image/png
```

The test server received `/quad/031313132223.png`.

**Put the script inside the JSON.** `"script": { "code": "function getUrl(tile, ctx) { … }" }` holds the text in the JSON file.
Then every line break is `\n` and every backslash is doubled. The file form is easier to read and to fix.

**Ask the server for a token once.** A script can make web requests when the source sets `"allowHttp": true`. `shared.locked`
lets the first tile get the token while the other tiles wait. `my-sources/token-js.js`:

```js
function getUrl(tile, ctx) {
  var token = shared.locked(function () {
    var t = shared.get("token");
    if (t === undefined) {
      t = http.get("http://127.0.0.1:8765/token").body;
      shared.set("token", t);
    }
    return t;
  });
  return ctx.urlBase + token + "/" + tile.z + "/" + tile.x + "/" + tile.y + ".png";
}
```

```
$ chart-grabber-cli probe --maps=my-sources --filter=token --at=-1.29,50.76 --probe-zoom=12
                                  GUID                 name            result
{7E1D0A00-3C5B-4F21-9A60-00000000000B}  Tutorial token (JS)  ok 400 image/png
```

The test server received `/token` once and then `/token-tiles/abc123/12/2033/1375.png`.

**What goes wrong.** Each case has a folder in `broken`. The limits are in the
[JavaScript reference](sources-javascript-reference.md#limits-and-errors).

```
$ chart-grabber-cli probe --maps=broken/js-http-off --at=-1.29,50.76 --probe-zoom=12
                                  GUID                 name                                result
{7E1D0A00-3C5B-4F21-9A60-00000000000D}  Token with http off  error: http is not defined at line 5
$ chart-grabber-cli probe --maps=broken/js-slow --at=-1.29,50.76 --probe-zoom=12
                                  GUID             name                             result
{7E1D0A00-3C5B-4F21-9A60-000000000027}  JS endless loop  error: script time limit exceeded
$ chart-grabber-cli probe --maps=broken/script-error --filter=JS --at=-1.29,50.76 --probe-zoom=12
                                  GUID             name                                                                                 result
{7E1D0A00-3C5B-4F21-9A60-000000000022}  JS syntax error  skipped: the download subsystem of this map is disabled: Expected token `;' at line 1
{7E1D0A00-3C5B-4F21-9A60-000000000021}        JS throws                            error: Cannot call method 'toString' of undefined at line 1
```

The `error:` rows end `probe` with exit code 4. A `skipped:` row does not change the exit code. In `download`, a tile
whose script throws counts as `missing`, and the exit code stays 0. Add `--strict` to make it 4. `download` refuses to start
with a source that is turned off, with exit code 3.

To see what a script does, use `log()`. On a terminal, the program prints each call on standard error as
`cg.maptype: script: <text>`. When standard error is a pipe, Qt sends the lines to the systemd journal. Set
`QT_FORCE_STDERR_LOGGING=1` to keep them on standard error. You can also look at the path that the test server receives.

**Where JavaScript differs from what you expect.**

- `Math.round(2.5)` is `3`. `pascal.round(2.5)` is `2`: a half goes to the even number. Use `pascal.round`, `pascal.div` and
  `pascal.mod` when a server was built for the rounding of Pascal or SAS.Planet. The [reference](sources-javascript-reference.md#pascal)
  lists them.
- `tile.z` counts from 0. `tile.zoom1` counts from 1.
- `ctx.state` and `shared` keep text. `shared.set("n", 5)` stores `"5"`.
- A top-level variable belongs to one download worker. Another worker does not see it. Use `shared` for values that all
  workers need.

## 8. When you need a `.zmp` folder

A `.source.json` file has no name for some keys of `params.txt`. A source that needs one of them is a `.zmp` folder.

| You need | Why a `.zmp` |
|---|---|
| Cookies (`AllowUseCookie`) | JSON has no key for them. |
| A page to load first (`UsePreloadPage`, `PreloadPage`) | JSON has no key for it. |
| `BanTiles/` pictures that mean "you are blocked" | JSON has `emptyTiles` only. |
| A source from SAS.Planet | It already is a `.zmp`. It works without a change. |

How to use a ready `.zmp` is in [sources-guide-zmp.md](sources-guide-zmp.md).

## 9. A real map from start to chart

This section uses a real server. The source is EMODnet Bathymetry, a depth shading of the European seas. EMODnet allows it
to be cached: its capabilities document says `Fees: None` and `AccessConstraints: none`. Its terms put the data
under CC BY 4.0. The depth shading is not an official nautical chart. Keep the credit line, and do not use it to navigate.

`sea-sources/emodnet.source.json`:

```json
{
  "format": 1,
  "guid": "{5B2E8C14-7A3D-4E69-B1F0-2C9D6A81E3A1}",
  "name": "EMODnet Bathymetry (European seas)",
  "group": "Sea",
  "url": "https://tiles.emodnet-bathymetry.eu/latest/mean_atlas_land/web_mercator/{z}/{x}/{y}.png",
  "contentType": "image/png",
  "ext": ".png",
  "nameInCache": "Guide_EMODnet_Bathymetry",
  "license": "EMODnet Bathymetry Consortium, CC BY 4.0",
  "maxConnections": 2,
  "navigationWarning": true
}
```

`maxConnections` keeps the load on the server low. `navigationWarning` makes the program print the notice of section 5.

```
$ chart-grabber-cli sources --maps=sea-sources
                                  GUID  kind                                name  content type  EPSG  cache  verdict
{5B2E8C14-7A3D-4E69-B1F0-2C9D6A81E3A1}   map  EMODnet Bathymetry (European seas)     image/png  3857      0       ok
$ chart-grabber-cli probe --maps=sea-sources --at=-1.29,50.76 --probe-zoom=12
                                  GUID                                name              result
{5B2E8C14-7A3D-4E69-B1F0-2C9D6A81E3A1}  EMODnet Bathymetry (European seas)  ok 52529 image/png
```

Make a small chart of the Solent: four tiles.

```
$ chart-grabber-cli run --maps=sea-sources --cache=emo-cache --source="EMODnet Bathymetry (European seas)" --bbox=-1.34,50.74,-1.24,50.78 --zooms=10-12 --out=charts/
…
warning: "EMODnet Bathymetry (European seas)": not for navigation. This source is not an official nautical chart; do not use it to navigate.
EMODnet Bathymetry (European seas)  z10  0/4 (0%)  downloaded 0 tiles 0.0 KB  left ~~ Kb ~~
EMODnet Bathymetry (European seas)  z12  4/4 (100%)  downloaded 4 tiles 264.3 KB  left ~0.0 KB ~00:00:00
EMODnet Bathymetry (European seas)
 zoom  tiles  present  marked missing  missing      size
   10      1        1               0        0   92.3 KB
   11      1        1               0        0   73.0 KB
   12      2        2               0        0   99.1 KB
total      4        4               0        0  264.3 KB
EMODnet Bathymetry (European seas)  export  100%
written: …/charts/emodnet.mbtiles  4 tiles  288.0 KB
```

**Add a script.** The capabilities document of the service (`https://tiles.emodnet-bathymetry.eu/wmts/1.0.0/WMTSCapabilities.xml`)
gives the layer `mean_atlas_land_latest` the bounds -70.5° to 43° longitude and 11° to 90° latitude. A tile outside that area is a
blank picture. A script can skip such tiles. The program then makes no request and stores no blank tile.
`sea-sources-js/emodnet-europe.js`:

```js
function getUrl(tile, ctx) {
  if (tile.lonRight < -70.5 || tile.lonLeft > 43 || tile.latTop < 11) {
    return "";
  }
  return template(ctx.urlBase);
}
```

`template(ctx.urlBase)` fills the tags of `url` for this tile. `sea-sources-js/emodnet-script.source.json` is the same source
with one more key, `"script": { "file": "emodnet-europe.js" }`, and another GUID and name. A tile in Europe works as before.
A tile in North America has no URL, so `probe` reports it and exits with 4:

```
$ chart-grabber-cli probe --maps=sea-sources-js --at=-1.29,50.76 --probe-zoom=12
                                  GUID                                        name              result
{5B2E8C14-7A3D-4E69-B1F0-2C9D6A81E3A2}  EMODnet Bathymetry (European seas, script)  ok 52529 image/png
$ chart-grabber-cli probe --maps=sea-sources-js --at=-100,30 --probe-zoom=6
                                  GUID                                        name                      result
{5B2E8C14-7A3D-4E69-B1F0-2C9D6A81E3A2}  EMODnet Bathymetry (European seas, script)  error: Tile does not exist
```

In a `download`, a tile with no URL counts as `missing`.
