LAV Filters - ffmpeg based DirectShow Splitter and Decoders
=============================

LAV Filters are a set of DirectShow filters based on the libavformat and libavcodec libraries
from the ffmpeg project, which will allow you to play virtually any format in a DirectShow player.

The filters are still under development, so not every feature is finished, or every format supported.

Install
-----------------------------
- Unpack
- Register (install_*.bat files)
	Registering requires administrative rights, and an elevated shell ("Run as Administrator")

Using it
-----------------------------
By default, the splitter will register for all media formats that have been
tested and found working at least partially.
This currently includes (but is not limited to)
	MKV/WebM, AVI, MP4/MOV, TS/M2TS/MPG, FLV, OGG, BluRay (.bdmv and .mpls)

However, some other splitters register in a "bad" way and force all players
to use them. The Haali Media Splitter is one of those, and to give priority
to the LAVFSplitter you have to either uninstall Haali or rename its .ax file
at least temporarily.

The Audio and Video Decoder will register with relatively high merit, which should make
it the preferred decoder by default. Most players offer a way to choose the preferred
decoder however.

Automatic Stream Selection
-----------------------------
LAV Splitter offers different ways to pre-select streams when opening a file.
The selection of video streams is not configurable, and LAV Splitter will quite simply
pick the one with the best quality.

Audio stream selection offers some flexibility, specifically you can configure your preferred languages.
The language configuration is straightforward. Just enter a list of 3-letter language codes (ISO 639-2),
separated by comma or space.

For example: `eng ger fre`. This would try to select a stream matching one of these languages,
in the order you specified them. First, check if an English track is present, and only if not,
go to German, and after that, go to French.

If multiple audio tracks match one language, the choice is based on the quality. The primary attribute here
is the number of channels, and after that is the codec used. PCM and lossless codecs have a higher priority
than lossy codecs.

Subtitle selection offers the most flexibility.
There are 4 distinct modes of subtitle selection.

#### No Subtitles
This mode is simple, by default subtitles will be off.

#### Only Forced Subtitles
This mode will only pre-select subtitles flagged with the "forced" flag. It'll also obey the language preferences, of course.

#### Default
The default mode will select subtitles matching your language preference. If there is no match, or you didn't configure
languages, no subtitles will be activated. In addition, subtitles flagged "default" or "forced" will always be used.

#### Advanced
The advanced mode lets you write your own combinations of rules with a special syntax. It also allows selecting subtitles
based on the audio language of the file.

The base syntax is simple, it always requires a pair of audio and subtitle language, separated by a colon, for example: `eng:ger`
In this example, LAV Splitter would select German subtitles if English audio was found.

Instead of language codes, the advanced mode supports two special cases: `*` and `off`.
When you specify `*` for a language code, it'll match everything. For example `*:eng`  will activate English subtitles, independent
of the audio language. The reverse is also possible: `eng:*` will activate any subtitles when the audio is English.

The "off" flag is only valid for the subtitle language, and it instructs LAV Splitter to turn the subtitles off.
So "eng:off" means that when the audio is English, the subtitles will be deactivated.

Additionally to the syntax above, the following flags can be appended to the subtitle token separated by a pipe symbol (`|`):
 - `d` for default subtitles
 - `f` for forced subtitles
 - `h` for hearing impaired
 - `n` for normal streams (not default, forced, or impaired).

In addition, you can also check for the absence of flags by preceding the flags with a `!`.
The advanced rules can be combined into a complete logic for subtitle selection by just appending them, separated with a comma or a space.
The rules will always be parsed from left to right, the first match taking precedence.

Finally, the rules can match the name of a stream, with some limitations. Only single words can be matched, as spaces are a separator for the next token.
A text match can be added to the end of the token with a `@` sign.

Example: (basic flag usage)
- `*:*|f`
  - On any audio language, load any subtitles that are flagged forced.

Example: (basic ruleset)
- `eng:eng|f eng:ger|f eng:off *:eng *:ger`
  - If the audio is English, load an English or a German forced subtitle track, otherwise, turn subtitles off.
  - If the audio is not English, load English or German subtitles.

Example: (flag usage with negation)
- `jpn:ger|d!f`
  - In the Japanese language, load German subtitles that have the default-flag but not together with forced-flag.
  - This is useful when you have files where the default and forced flags are set together.

Example: (advanced ruleset for files with multiple audio and subtitle-tracks)
- `jpn:ger|d!f  jpn:ger|!f  jpn:ger  ger:ger|f  ger:eng|f  ger:*|f`
  - On Japanese audio, try to load German full subs (default but not forced), then unforced, and at last any german subs if there are no unforced subs.
  - On German audio load only forced subs in the following order: German, English, any.

Example: (text match)
- `*:eng@Forced`
  - On any audio, select english subtitle streams with "Forced" in the stream title.

Blu-ray Support
-----------------------------
To play a BluRay, simply open the index.bdmv file in the BDMV folder on the BluRay disc.
LAV Splitter will then automatically detect the longest track on the disc (usually the main movie),
and start playing.
Alternatively, you can also open a playlist file (*.mpls, located in BDMV/PLAYLIST), and LAV Splitter
will then play that specific title.

In future versions, you'll be able to choose the title from within the player, as well.

Compiling
-----------------------------
Compiling is pretty straightforward using VS2022 (included project files).
Older versions of Visual Studio are not officially supported, but may still work.

CMake can build the x86 and x64 filters with both MSVC and Clang (the Visual Studio ClangCL toolset). The same build also configures and builds FFmpeg and its extras four times, once for each of those compilers and architectures. FFmpeg, dav1d, libxml2, Speex, OpenCORE AMR, zlib, and bzip2 are compiled with `cl.exe` or `clang-cl`. MSYS2 (`C:\msys64\usr\bin\bash.exe`) is only the configure and make shell. That step also needs NASM, Meson, Ninja, and the Visual Studio C++ tools, including ClangCL.

    python -m pip install meson ninja

    cmake -S . -B build -DLAV_BUILD_ALL=ON
    cmake --build build --config Release

Binaries are written to `dist\msvc\Win32`, `dist\msvc\x64`, `dist\clang\Win32`, and `dist\clang\x64`. Each directory receives that variant's FFmpeg DLLs and the matching LAV Filters. A single variant can be configured with the Visual Studio generator (`-A Win32` or `-A x64`, and `-T ClangCL` for Clang). One FFmpeg variant can be built on its own, for example `cmake --build build --target ffmpeg-clang-x64`.

The Inno Setup 7 installer packages the MSVC x86 and x64 outputs. Install Inno Setup 7, then:

    cmake --build build --config Release --target installer

The setup executable is written to `dist`.

The build number in the version (the `-N` in `0.83.0-N`) is the number of upstream LAV Filters commits in this checkout since the last upstream release. Add the upstream repository as a remote named `upstream` and fetch it; the count uses the merge-base of `HEAD` and `upstream/master`, so a fetch does not raise the number until those commits are merged. Without that remote the count falls back to `origin/master`, which includes this fork's own commits:

    git remote add upstream https://github.com/Nevcairiel/LAVFilters.git
    git fetch upstream

FFmpeg is included as a submodule, pointing to a custom fork with patches for LAV and DirectShow. The CMake matrix builds the MSVC and Clang copies. TLS uses Schannel.

The custom fork of FFmpeg can be found here:
https://github.com/bryanzim/FFmpeg

libbluray is included as a submodule, pointing to a custom fork with patches for LAV.

The custom fork of libbluray can be found here:
https://github.com/bryanzim/libbluray

Python files are checked with Ruff 0.17.8. The `develop` and `master` branches run that check in GitHub Actions.

    python -m pip install -r requirements-dev.txt
    ruff check .
    ruff format --check .

Feedback
-----------------------------
GitHub Project: https://github.com/Nevcairiel/LAVFilters
Doom9: https://forum.doom9.org/showthread.php?t=156191
