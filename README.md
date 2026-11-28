# Chart Grabber CLI

Chart Grabber downloads map tiles of the area you choose and saves them in one file. You copy the file to the boat and
open it in OpenCPN as a chart, with no internet at sea. The program is called `chart-grabber-cli`. You type commands
into it; it has no windows. The Chart Grabber plugin for OpenCPN can run it for you:
[plugin page](https://github.com/Sea-For-Friends/chartgrabber_pi).

It does not show maps, plan routes or convert official vector charts.

## Systems it runs on

- Debian 12: 64-bit PC
- Debian 13: 64-bit PC and ARM 64-bit
- Raspberry Pi OS 64-bit (the "trixie" version, which is Debian 13): ARM 64-bit, uses the Debian 13 ARM package
- Raspberry Pi OS 32-bit, and Debian 12 and 13 for 32-bit ARM (armhf): Raspberry Pi 2, 3, 4, 5 and Zero 2 W; not
  the first Pi Zero or Pi 1
  (Raspberry Pi OS 32-bit reports the OpenCPN ABI `raspbian-armhf`; it uses the same linux-armhf bundle)
- Ubuntu 24.04 and 26.04: 64-bit PC and ARM 64-bit
- macOS 12 and newer: Apple Silicon and Intel Macs
- Windows 10 and 11: 64-bit PC
- OpenCPN installed from Flathub (Flatpak runtimes 24.08 and 25.08): 64-bit PC and ARM 64-bit

## Download

| Your system | File |
|---|---|
| Debian 12, 64-bit PC | [chart-grabber-cli_2026.11.3_debian12_amd64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_debian12_amd64.deb) |
| Debian 13, 64-bit PC | [chart-grabber-cli_2026.11.3_debian13_amd64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_debian13_amd64.deb) |
| Debian 13, ARM 64-bit, and Raspberry Pi OS 64-bit | [chart-grabber-cli_2026.11.3_debian13_arm64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_debian13_arm64.deb) |
| Ubuntu 24.04, 64-bit PC | [chart-grabber-cli_2026.11.3_ubuntu2404_amd64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_ubuntu2404_amd64.deb) |
| Ubuntu 24.04, ARM 64-bit | [chart-grabber-cli_2026.11.3_ubuntu2404_arm64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_ubuntu2404_arm64.deb) |
| Ubuntu 26.04, 64-bit PC | [chart-grabber-cli_2026.11.3_ubuntu2604_amd64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_ubuntu2604_amd64.deb) |
| Ubuntu 26.04, ARM 64-bit | [chart-grabber-cli_2026.11.3_ubuntu2604_arm64.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_ubuntu2604_arm64.deb) |
| Debian 13, ARM 32-bit (armhf), and Raspberry Pi OS 32-bit (trixie) | [chart-grabber-cli_2026.11.3_debian13_armhf.deb](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli_2026.11.3_debian13_armhf.deb) |
| Other Linux (64-bit PC), Debian 12+ or Ubuntu 24.04+ | [chart-grabber-cli-2026.11.3-linux-x86_64.tar.gz](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli-2026.11.3-linux-x86_64.tar.gz) |
| Other Linux (ARM 64-bit), Debian 12+ or Ubuntu 24.04+ | [chart-grabber-cli-2026.11.3-linux-arm64.tar.gz](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli-2026.11.3-linux-arm64.tar.gz) |
| Raspberry Pi OS 32-bit, Debian 12 or 13 armhf (Raspberry Pi 2 and newer, not Pi Zero or Pi 1) | [chart-grabber-cli-2026.11.3-linux-armhf.tar.gz](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli-2026.11.3-linux-armhf.tar.gz) |
| macOS 12 and newer, Apple Silicon and Intel | [chart-grabber-cli-2026.11.3-macos-universal.tar.gz](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli-2026.11.3-macos-universal.tar.gz) |
| OpenCPN from Flathub (Flatpak 24.08 or 25.08) | the "Other Linux" file above for your computer: 64-bit PC or ARM 64-bit |
| Windows 10 and 11, 64-bit PC | [chart-grabber-cli-2026.11.3-win64.zip](https://github.com/Sea-For-Friends/chart-grabber-cli/releases/download/v2026.11.3/chart-grabber-cli-2026.11.3-win64.zip) |

All files, and the checksums to verify them, are on the [releases page](https://github.com/Sea-For-Friends/chart-grabber-cli/releases).

## Install

1. Download the file for your system from the table.
2. Install it.
   - Debian, Ubuntu, Raspberry Pi OS: open a terminal in the folder with the file and run
     `sudo apt install ./chart-grabber-cli_*.deb`.
   - Linux tar.gz: needs the packages `libopengl0 libglx0 libegl1`. Unpack it with `tar xzf chart-grabber-cli-*.tar.gz`,
     then run `./chart-grabber-cli-*/chart-grabber-cli`. The same file works inside OpenCPN's Flatpak.
   - macOS: unpack it with `tar xzf chart-grabber-cli-*-macos-universal.tar.gz`. The program has no Apple developer
     signature, so macOS may refuse to start a copy downloaded with a web browser. Then clear the download mark of the
     folder once: `xattr -dr com.apple.quarantine chart-grabber-cli-2026.11.3-macos-universal`.
   - Windows: unzip the file. The [Windows guide](docs/user/windows-guide.md) shows each click.
3. Check that it runs. On Debian, Ubuntu and Raspberry Pi OS with the package type `chart-grabber-cli --help`. From a
   tar.gz (Linux or macOS) run `./chart-grabber-cli-*/chart-grabber-cli --help`. On Windows run
   `chart-grabber-cli.exe --help` in the unzipped folder.

You then see a list of commands.

## Make your first chart

The program brings no map sources. You need a folder of map-source definitions and you give it to every command.
The [user guide](docs/user/cli-guide.md) explains how to list the sources, check the size of a download, download an
area and write the chart. Windows users start with the [Windows guide](docs/user/windows-guide.md).

Some map providers forbid bulk download in their terms of use. Read the terms of a source before you use it. You are
responsible for what you download.

## More documents

- [User guide](docs/user/cli-guide.md)
- [Windows guide](docs/user/windows-guide.md)
- Using the charts with Signal K or AvNav: [Using the charts with other navigation software](docs/user/integrations.md)
- [Map sources: use ready ones, write your own](docs/user/sources-guide.md)
- [Map sources: reference of the source file](docs/user/sources-reference.md)
- [Map sources: JavaScript reference](docs/user/sources-javascript-reference.md)
- [Map sources: use a `.zmp` folder from SAS.Planet](docs/user/sources-guide-zmp.md)
- [Changelog](CHANGELOG.md)
- [Building from source](BUILDING.md)
- [Security](SECURITY.md)

## About

Chart Grabber is an independent port of the tile downloader and chart tools of
[SAS.Planet](https://github.com/sasgis/sas.planet.src). It is not an official SAS.Planet project, and it is not
affiliated with or endorsed by SAS.Planet, OpenCPN or OpenCPN's Chart Downloader plugin. Thanks to the SAS.Planet
authors.

It is free software under the GNU General Public License, version 3 or later, like the original. See [LICENSE](LICENSE).
