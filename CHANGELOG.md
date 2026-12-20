# Changelog

All notable changes to `chart-grabber-cli` are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

The text the program prints is a contract: a change to the columns of the `sources` table, the `written:` line, the
progress line or `--version` always gets an entry here.

## [Unreleased]

## [2026.12.2] — 2026-12-20

### Fixed
- On Windows, two download threads sometimes made the same new cache folder at the same time. Then tiles were lost, and the download sometimes stopped at the end with "The chart could not be written". The program now makes cache folders one at a time.
- If the program cannot make a cache file, it counts that tile as missing and completes the chart.

## [2026.12.1] — 2026-12-15

### Added
- Areas across the 180° meridian work in one job and one MBTiles file. Give `--bbox` with west above east (`--bbox=179,-18,-178,-17`), a route that goes over 180°, or a `.hlg` ring with longitudes beyond 180°; the corridor of a route near 180° is no longer cut. A box wider than 270° is refused with a question if west and east are swapped. For such an area the `bbox` column of `estimate` (and its field in the TSV record) is the sum of the rectangles of its two sides, and the MBTiles `center` lies inside the area.
- `--out-suffix SUFFIX` (job file key `OutSuffix`) writes each chart file to its name plus SUFFIX, for example `charts/solent.mbtiles.new` beside `charts/solent.mbtiles`, and never touches the file of that name, so a program that keeps the chart open can replace it itself afterwards. It works for the base and the overlay file of `run` and `export`; the `written` line and record name the new file. An existing file of the new name is replaced only with `--overwrite`; after a failure or an interruption that file is as it was before the run.

### Changed
- A `*.source.json` file with a key the program does not know now loads. The key is skipped and one warning names every skipped key of the file, for example `warning: Skipped unknown key "bounds" in map solent.source.json`; before, the file was not loaded. The same holds for a job file (`--job`): an unknown key or section is skipped and named in one warning, for example `warning: Skipped unknown key "[Job] Bounds" in job file solent.conf`; before, the program stopped with exit code 2. So source and job files written for a later version work with this one. A key that differs from a known source-file key only in letter case (`maxzoom` for `maxZoom`), a job-file key in the wrong section (`Threads` in `[Job]`), a missing required key, a wrong value and an unknown command-line option still stop that file from loading, or the program for a job file or an option, as before.
- The Linux tar.gz bundles (x86-64, ARM 64-bit, ARM 32-bit) now carry the libglvnd libraries libEGL, libGLX, libOpenGL and libGLdispatch, so the program starts on a Linux system or container that has no OpenGL packages. The packages `libopengl0 libglx0 libegl1` are no longer a requirement of the bundle; the `.deb` still depends on them.
- An export writes its MBTiles file to the storage before the file gets its final name, and syncs the folder after the rename. A failed write fails the export (exit code as for any export failure), removes the unfinished file and keeps the old file of `--overwrite`. A file system that cannot flush the file to the storage is not a failure: the file is renamed unflushed and one warning is printed.
- A `.hlg` ring with an edge longer than 180° of longitude (such as 179 to -179, the closing edge and holes too), and so a ring that goes round the world, are refused with exit 3 and a text that names the two remedies: a vertex in the middle of the edge, or longitudes past 180 (179 and 181). Before, such a ring was read the long way round the world or cut at 180° without a word. A ring from -180 to 180 that covers the whole width is still accepted. Resuming an old session is not affected.
- A box with west equal to east, and a box with south not below north, now have their own error texts. A saved session of an area across 180° keeps both sides when it is resumed. The warning that a resumed route session covers the first part only is gone, because a route with several parts kept all of them.
- The source guides are rewritten. `sources-guide.md` is one path from using ready sources to writing a JSON source with JavaScript, with a worked example on a real map. The new `sources-reference.md`, `sources-javascript-reference.md` and `sources-guide-zmp.md` hold the reference and the notes on SAS.Planet `.zmp` folders. The tutorial is now part of the guide.
- The progress line of `download` shows the zoom as `--zooms` does (0-based): `--zooms=19-20` prints `z19` and `z20`, not `z20` and `z21`.

### Fixed
- A new download of an area of several parts (a `.hlg` file with several rings, a route of several parts) no longer leaves tiles out. Before, the count of tiles (the table of `estimate`, `download` and `run`, the progress) could differ from the tiles of the parts when a part ends on the border of a tile, and the download stopped at the count, so tiles of a later part were never requested although the run ended with exit 0. Now the count, the fill report, the prune and the export use the same tiles. A multi-part area is counted by walking its tiles, which takes longer on a large area at a high zoom; Ctrl-C ends the count. A session saved by an earlier version keeps its old count when it is resumed; `--restart` gives it the new rule. A session saved now has a new line, `WalkByParts=1`, that an earlier version ignores.

## [2026.11.3] — 2026-11-13

### Added
- A `.deb` for Debian 13 on 32-bit ARM (armhf) and Raspberry Pi OS 32-bit (trixie), `chart-grabber-cli_<version>_debian13_armhf.deb`,
  next to the armhf bundle.

### Changed
- New MBTiles files have a unique key on the tile (zoom, column, row), as MBTiles 1.3 asks. A tile written twice into
  one file is stored once. Files that were written before are not changed.
- The table that `download` and `run` print before fetching now counts the tiles and missing-tile markers that a
  new model run makes the download request again, so it no longer shows about 0 KB for a frame that is fetched
  again. The `estimate` command is unchanged.
- A tile that the server refuses (HTTP 401, 403, 451) is reported as `Server refused: HTTP <code>` instead of
  `Error connecting to server`. A streak of them stops the run with `the server refused N tiles in a row: HTTP <code>`
  and exit code 4 (before: `no connection to the server ...`). A run in which every tile was refused and none was
  already stored ends with exit code 4; a run with some refused tiles prints a warning.
- When a server refuses a tile with HTTP 403, the program asks once more with curl's User-Agent (`curl/<version>`). If
  the server accepts it, the program uses it for that server until the end of the run (`-v` says so). Sources that set
  their own `User-Agent`, and a `UserAgentString` set in `chart-grabber.conf`, are not affected. Digital Earth Africa's
  imagery service works again.

## [2026.11.1] — 2026-11-05

### Added
- A weather source whose provider names the model run (`reference_time`): a new run of a frame already downloaded
  replaces its cached tiles and retries the tiles the old run did not serve, with a note on stderr. The `snapshot`
  record has a fifth field, the run (empty without one), and the `snapshot` line adds `, model run ...`.
- A guide for showing the charts in Signal K and AvNav: `docs/user/integrations.md`.

### Changed
- The estimate table printed by `estimate`, `run` and `download` names its second column `z+1` (the same zoom level
  counted from 1) instead of the old label; the text columns move left by two blanks. `zoom` and
  `--format=tsv|json` are unchanged.
- The `.deb` packages carry the copyright file and a short README with the links to the guides on GitHub, not the
  guides themselves.

### Fixed
- Two runs of the same download job (same job id under `AutoSave`) can no longer write one session folder at the same
  time. The second run exits with code 3 and a message naming the pid and host of the holder, `resume` skips such a
  file, and a lock left by a dead process on the same host is taken over.
- `download` and `run` refused by the job lock (exit code 3) no longer write a `phase download` record to
  `--progress=lines` for a run that never started.
- `resume` of a saved state file kept outside the `AutoSave` folder now locks the job folder its session names, so a
  second run of the same job is refused as for a file inside it.

## [2026.10.14] — 2026-11-02

### Added
- A Linux bundle for 32-bit ARM, `chart-grabber-cli-<version>-linux-armhf.tar.gz`, for Debian 12 and 13 armhf and
  Raspberry Pi OS 32-bit on ARMv7 and newer boards (Raspberry Pi 2, 3, 4, 5 and Zero 2 W; not the ARMv6 Pi Zero and
  Pi 1). It carries its own libraries and needs no `LD_LIBRARY_PATH`.
- A macOS universal bundle (Apple Silicon and Intel), `chart-grabber-cli-<version>-macos-universal.tar.gz`.

### Changed
- The Linux bundles for 64-bit PC and ARM 64-bit run on glibc 2.35 and newer (before: 2.36), and they work inside
  OpenCPN's Flatpak with the 24.08 and 25.08 runtimes.
- On 32-bit ARM Linux and on Apple Silicon, the script functions documented as Extended precision (exp, ln, sin, cos,
  arctan, non-integral powers) are computed in double precision. Results can differ from x86 in
  the last digits.

### Fixed
- On 32-bit ARM Linux, a tile date in an archive-format cache no longer breaks the writer. Dates after 2038 are stored
  as the latest date a 32-bit system can hold, and the "no date" mark written by 64-bit systems reads back as the same
  date. 64-bit systems write and read exactly what they did before.

## [2026.10.13] — 2026-10-30

### Added
- Self-contained Linux bundles `chart-grabber-cli-<version>-linux-x86_64.tar.gz` and
  `chart-grabber-cli-<version>-linux-arm64.tar.gz`. They carry their own libraries, need no `.deb` and no
  `LD_LIBRARY_PATH`, and replace the single-file Linux x86-64 binary of 2026.10.11.

### Changed
- The Linux bundles use their own font configuration and the bundled DejaVu Sans font instead of the system's, so a
  system with a newer fontconfig (Arch, CachyOS) no longer prints "Fontconfig warning" lines on stderr. The font setup
  goes to `<datadir>/fontroot`; without `--datadir` it goes to `$XDG_CACHE_HOME/chart-grabber/fontroot`, with
  `$XDG_RUNTIME_DIR/chart-grabber-fontroot` as a fallback. Pass `--datadir` on every call, `--version` included, to
  keep it in one place.
- The Linux bundles do not carry OpenGL libraries. On Debian and Ubuntu the system needs the packages
  `libopengl0 libglx0 libegl1`; installing `opencpn` already pulls them in.
- NOTICE and README state that Chart Grabber CLI is an independent port of SAS.Planet, not an official SAS.Planet
  project, and credit the SAS.Planet development team.

### Fixed
- Several copies of the program starting at once on a fresh data directory no longer print
  "Fontconfig error: No writable cache directories".
- A Linux program moved to another directory finds `proj.db` next to the executable.

## [2026.10.11] — 2026-10-25

The first public release.

### Added
- `.deb` packages for Debian 13 and 12 and Ubuntu 24.04 and 26.04 on amd64, and for Debian 13 and Ubuntu 24.04 and
  26.04 on arm64. A Windows x64 zip and a single-file Linux x86-64 binary.
- The Debian package and the Windows zip carry the sources tutorial and its example sources (`examples/sources/`).

### Changed
- A `*.source.json` source whose script has a syntax error, has no `getUrl`, or fails in its top-level code now shows
  the reason (the script engine's message with the line) in the verdict column of `sources`, in `probe` as
  `skipped: ...`, and when `download` refuses to start. Before, `sources` said `ok` and `probe` said
  `error: Tile does not exist`. `probe` no longer exits 4 for such a source: it is a `skipped:` row and does not count
  toward the exit code. A `getUrl` that throws is still a failure of its tile.
- On Windows, when moving `%APPDATA%\chart-grabber` to `%LOCALAPPDATA%\chart-grabber` fails partway, the note on stderr
  is `note: cannot move <old> to <new> (<reason>); moved: <names>; left in <old>: <names>` (before:
  `the cache starts empty`). A name present in both folders is not moved, and the note ends
  `; not moved, the name is in both folders: <names>; <old> is left with it, resolve by hand`.

### Fixed
- With a directory as `--out`, a `*.source.json` source is written as `<name>.mbtiles`, like a `.zmp` source (before:
  `<name>.source.json.mbtiles`).

[Unreleased]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.12.1...HEAD
[2026.12.1]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.11.3...v2026.12.1
[2026.11.3]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.11.1...v2026.11.3
[2026.11.1]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.10.14...v2026.11.1
[2026.10.14]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.10.13...v2026.10.14
[2026.10.13]: https://github.com/Sea-For-Friends/chart-grabber-cli/compare/v2026.10.11...v2026.10.13
[2026.10.11]: https://github.com/Sea-For-Friends/chart-grabber-cli/releases/tag/v2026.10.11
