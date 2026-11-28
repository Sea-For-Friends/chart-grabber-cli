# chart-grabber-cli: use a ready SAS.Planet `.zmp` source

This guide shows how to use a `.zmp` folder that someone wrote for SAS.Planet. It does not show how to write one, and it
does not teach Pascal scripts. To write your own source, use the JSON format in [sources-guide.md](sources-guide.md).

## What a `.zmp` is

A `.zmp` is a folder whose name ends in `.zmp`. It holds a text file `params.txt` and sometimes a Pascal script
`GetUrlScript.txt`. SAS.Planet uses this format. A folder written for SAS.Planet works in `chart-grabber-cli` without a change,
except for the cases in [What does not work](#what-does-not-work).

## How to use one

1. Check the folder before you use it. Read `params.txt` and, if it is there, `GetUrlScript.txt`. See [Security](#security).
2. Put the folder into a directory of your own, for example `my-sources`. The program finds `.zmp` folders anywhere below
   the folder that you give to `--maps`, up to six levels deep. Folders whose name starts with a dot are skipped.
3. List the sources. A folder that the program cannot use is named in a warning, and it is missing from the table:

```
$ chart-grabber-cli sources --maps=my-sources --filter="Tutorial XYZ"
                                  GUID  kind                 name  content type  EPSG  cache  verdict
{7E1D0A00-3C5B-4F21-9A60-000000000001}   map         Tutorial XYZ     image/png  3857      0       ok
{7E1D0A00-3C5B-4F21-9A60-000000000002}   map  Tutorial XYZ (JSON)     image/png  3857      0       ok
```

The first row is the `.zmp` folder `my-sources/xyz.zmp` of the example files. The second row is a JSON source.

4. Ask the server for one tile. `--at` is the longitude and latitude and `--probe-zoom` is the zoom level, counted from 0:

```
$ chart-grabber-cli probe --maps=my-sources --filter="Tutorial XYZ" --at=-1.29,50.76 --probe-zoom=12
                                  GUID                 name            result
{7E1D0A00-3C5B-4F21-9A60-000000000001}         Tutorial XYZ  ok 400 image/png
{7E1D0A00-3C5B-4F21-9A60-000000000002}  Tutorial XYZ (JSON)  ok 400 image/png
```

5. Download a small area with your own `--cache` directory, as in [sources-guide.md](sources-guide.md#1-use-ready-sources).

If a source is missing and no warning appears, it lies deeper than six folders, or inside a folder whose name starts with a
dot. The `verdict` column says `ok` when a chart can be made. Any other text is the reason it cannot.

## Security

A `.zmp` folder from another person can carry a script. The script runs once for each tile. It can build a URL. With
`IsUseDownloaderInScript=1` in `params.txt`, it can also make web requests to any address. Before you use a folder:

- Read `params.txt`. Look for `IsUseDownloaderInScript=1`.
- Read `GetUrlScript.txt`. Look for `Downloader.DoHttpRequest`.
- Do not use a folder that you do not understand.

A script cannot do these things, and you cannot switch the limits off:

- `SaveToLocalFile` writes nothing and returns `0`. `FileExists` always says `False`.
- `Downloader.DoHttpRequest` with a `file:///` address returns status `0`. `http` and `https` work.
- A script that runs longer than 5 seconds, or for about fifty million steps, is stopped and that tile fails.
- `WriteLn` writes nowhere while tiles are downloaded.

## What does not work

The program reads most keys of `params.txt`. These differences matter:

| In the `.zmp` | What happens here |
|---|---|
| A crop (`TileRLeft`, `TileRTop`, `TileRRight`, `TileRBottom`) or a cut (`CutCountX`, `CutCountY`, `CutSizeX`, `CutSizeY`, `CutTileX`, `CutTileY`, `CutToSkip`) is switched on | The source is refused at download with `has crop or cut after download switched on; this is not supported`. |
| `CacheType=9` (memory only) | Treated as the default file cache. |
| `EPSG` other than 3857 | A chart can be made only from 3857. |
| `UseDwn=0` | `sources` says `downloads are disabled for this map`. |
| `IsReadOnly=1` or `AllowAdd=0` | A download is refused with `the cache of this map is read-only`. |
| A script that does not compile | The program ignores the script **without a message** and requests `DefURLBase` as it is. `probe` may still say `ok`. A byte-order mark at the start of `GetUrlScript.txt` also stops it from compiling. |
| `BanIfLen`, `UseGenPrevious`, `Usedel`, `Usesave`, `Usestick`, `DelAfterShow`, `active`, `UseAntiBan` | Not read. |
| A key that the program does not know | Ignored without a warning. A misspelt key goes unnoticed. |
| The vector keys `IsForceTextColor`, `IsForceShadowColor`, `IsForceFontSize`, `IsForceIconSize`, `IsForceIconName`, `IsForceLineColor`, `IsForceLineWidth` and `IsForceFillColor`, and menu and screen keys: `pnum`, `LayerZOrder`, `DefHotKey`, `HotKey`, `separator`, `Enabled`, `CanShowOnSmMap`, `BigIconName`, `SmallIconName`, `MapCenter`, the `[ViewInfo]` section, the vector sections `[PARAMS_Vector_*]` | Read and not used. |
| `info.txt`, `index.html` and the icon files | Not used. |

Pascal scripts are a subset of the language. A script that uses `record` or `type` declarations, classes or units does not
compile. The script cannot read or write files. A script that sets `ResultURL` to an empty string means "no tile here":
the program makes no request, and that is not an error.

These keys work as in SAS.Planet and have no equivalent in a `.source.json` file: `AllowUseCookie`, `UsePreloadPage`
and `PreloadPage`, `IteratorSubRectSize`, `Proj4Args`, `projection`, `sradiusa` and `sradiusb`, `MainStorageContentType`, the
cache keys `AllowRead`, `AllowScan`, `AllowAdd`, `AllowDelete`, `AllowReplace`, `UseMemCache` and its relatives, and
the folder `BanTiles/`. Pictures in `EmptyTiles/` and `BanTiles/` count as "no tile" and
"blocked": a tile that equals one of them is not stored. A `.zmp` that is a zip file keeps both folders.

The keys `GUID`, `name`, `ParentSubMenu`, `asLayer`, `Version`, `License`, `DefURLBase` (and `URLBase`), `ServerNames`,
`RequestHead`, `ContentType`, `Ext`, `DefaultContentType`, `IgnoreContentType`, `DetectContentType`, `MimeTypeSubst`, `EPSG`,
`NameInCache`, `CacheType`, `Sleep`, `MaxConnectToServerCount`, `TermsOfUseWarning`, `NavigationWarning`, `MaxZoom` and the
`Snapshot…` keys have a JSON name. The table is in [sources-reference.md](sources-reference.md#keys).

`params.txt` is UTF-8, with or without a byte-order mark. A file that is not valid UTF-8 is read as Windows-1251, without an
error. Key names are not case-sensitive. When a key appears twice, the first counts. Text that depends on the language can
carry a code (`name_ru=…`). The program reads `name` and `name_en` and ignores the other codes.

## Troubleshooting

**`warning: There is an error Empty GUID in map nogui.zmp`** (the source is missing from `sources`)
The `GUID` line is missing, empty, malformed or all zeros. Make one with `uuidgen`.

**`warning: There is an error Not found "params.txt" in zmp in map demo.zmp`**
The folder `demo.zmp` has no `params.txt` directly inside it. The file must be in the folder itself, not in a sub-folder.

**`error: Division by zero at line 9`** (in `probe`, exit 4)
The script failed while it built the URL. The message names the line of `GetUrlScript.txt`. A runtime error stops one tile
and not the run.

**The URL looks wrong and the script seems right.**
The script did not compile and the program ignored it. Look at the path that your test server receives. Look for a typo, a
language construct that the subset does not have, or a byte-order mark at the start of the file.

**Names with a letter outside ASCII look wrong.**
`params.txt` was not UTF-8. Save it again as UTF-8.

More messages are in [sources-reference.md](sources-reference.md#troubleshooting).
