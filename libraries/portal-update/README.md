# portal-update: the update engine

One engine installs Portal, updates it by fetching only the files that changed, changes version up or down,
repairs it and removes it. The installer (`installer/host`) and the launcher (`launcher/updater`) link the same
static library, `portal_update`. The API is `include/portal/update.h`; the plan it belongs to is
`tools/dev/INSTALLER.md`.

C++23 (for `std::expected`), no Qt. On Windows it uses WinHTTP, BCrypt and zlib and nothing else.

## How a release is fetched

Measured on the 2.1.0 and 2.1.1 releases before anything was built:

- GitHub answers a release download with a 302 to a signed Azure Blob URL that lasts about an hour. The blob
  answers single ranges with 206. The engine resolves the redirect once per stage, sends every range to the
  blob, and resolves it again when the blob says 403.
- Multi-range (`bytes=a-b,c-d`) is refused with 501. So neighbouring entries are fetched as one contiguous range,
  and a gap between two changed entries is fetched across when that is cheaper than another request.
- Four connections filled a 200 Mbit/s line; one gave half of that, and more than four did not help.
- The zip is made by Info-ZIP (`zip -r -9`) on Linux: stored and deflate only, no Zip64, no data descriptors.
  The local header's extra field is not the central directory's, so its length is only known from the local
  header itself. That is why the manifest carries `data`, the offset of an entry's first compressed byte, beside
  `offset`.
- From 2.1.0 to 2.1.1, 7 of 1,500 files changed: 16.6 MB to fetch instead of the 154 MB zip, 2.7 s at 50 Mbit/s.

## portal-files.json, the manifest of a release

CI writes it from the zip it just made (`.github/scripts/portal-files.py write`), fetches every entry back by
range from the local zip and checks it (`portal-files.py check`), and attaches it to the release.

```json
{
  "schema": 1,
  "version": "2.2.0",
  "platform": "windows-x64",
  "published": "2026-12-20T12:00:00Z",
  "archive": { "name": "PortalLauncher-Windows-MSVC-2.2.0.zip", "size": 154338267, "sha256": "…" },
  "files": [
    { "path": "portallauncher.exe", "size": 31926784, "sha256": "…", "offset": 113135094, "data": 113135163,
      "csize": 15595189, "method": 8 }
  ]
}
```

- `path`: `/` separated, relative to the install folder. Refused, so the whole manifest is refused: an empty path
  or segment, `.` or `..`, a drive (`C:`), a leading `/` or `\`, a backslash, a colon anywhere, a control
  character, a segment ending in a dot or a space, a Windows device name (`CON`, `NUL`, `COM1`, …), a `~` followed
  by a digit (an 8.3 short name such as `PORTAL~1.JSO` can be another file's second name), a path over 1,024 bytes
  or not UTF-8, the engine's own `portal-install.json` and `.portal-update/`, two paths that are the same on
  Windows (case ignored), and a file where another path needs a folder. `tests/path-rules.json` is the table both
  the engine's tests and `portal-files.py selftest` check, so CI refuses whatever the engine would; CI also
  refuses any path that is not ASCII, so case folding never depends on which side folds.
- `offset`: the entry's local file header. `data`: its first compressed byte. `csize`: compressed size.
  `method`: 0 stored, 8 deflate. A client fetches `[data, data + csize)`.
- `files` is sorted by `offset`.
- Zip64 and data descriptors are fine: the fields above are what is read, never the local header's sizes.
- Only what is installed is listed. What a release keeps beside it (`PortalLauncher-Symbols-<v>.zip`, the
  Setup) is not in the zip, and `portal-files.py write` refuses a zip that holds a symbol file.

A release from before the manifest (2.1.1 and older) is installed from its whole zip, checked against the zip's
sha256 from the release body (or GitHub's `digest`, where the API gives one; it may be `null` for older
assets); the engine then writes the manifest itself from what it unpacked.

### The formats last

The installer is one exe that never changes, so the engine in it reads every release to come. These rules hold
for `portal-files.json`, the release list, `releases.json` and `portal-latest.txt`, for ever:

- **Fields are only ever added.** None is renamed, removed or given another meaning, and every reader ignores
  the fields it does not know (`tests.cpp` `formats_last` reads files with fields from the future).
- **`schema` goes up only for a change an older reader cannot read past.** A reader that finds a `schema` above
  its own (1) does not fail: it takes the two things every schema keeps, `version` and `archive` (`name`, `size`,
  `sha256`), and installs the release from its whole zip, checked against that sum, as it does a release from
  before the manifest. So `version` and `archive` keep their names and meaning in every schema.
- **`portal-latest.txt` only grows at the end.** Lines 1 to 5 keep their place and meaning; later lines are
  ignored.
- **A release is a tag of the form x.y.z** (numbers), with `-suffix` for a pre-release. Anything else, the web
  installer's own release `installer` above all, is not a version and is skipped. Releases are ordered by
  version, never by the order or the dates a list gives.
- **Nothing in the engine expires.** It carries no version, date or certificate of its own: it sends no dated
  `X-GitHub-Api-Version`, trusts Windows' own certificate store, and makes every address from three that are
  data in `Options`.
- **One path never breaks:** `releases/latest/download/portal-latest.txt`, then the files of that release under
  `releases/download/<tag>/`, by their fixed names. If the GitHub API changes shape, or answers with nothing the
  engine can read, the engine goes on to the website's copy and then to that path.

The manifest's sha256 is published twice, both over HTTPS from GitHub: as line 5 of `portal-latest.txt`, and as
`sha256 portal-files.json <hex>` in the release body's generated comment, beside the zip's. GitHub's own
`digest` of the asset is checked too when the API gives one.

When GitHub fails or limits the rate, the release list (and so those sums) comes from the website's copy. Every
file's address is still made by the engine, `Options::downloadsUrl` + the tag + the file's fixed name
(`portal-files.json`, `PortalLauncher-Windows-MSVC-<tag>.zip`); the addresses a list gives are never used. So the
website can say which releases there are, but cannot send a file that is not one of Portal's releases, nor one
release's files under another's version: the manifest names its own version and must agree, and a release from
before the manifest is found only under its own tag. Every file is checked against its sum before it goes in, and
the list is put in order by version, not by the dates it gives.

What a website that has been broken into can still do with that list:

- leave a release out, so that people stay on an older one;
- mark a pre-release as a release, so that the stable channel is offered it;
- give its own release notes and release page link, which the launcher shows.

It cannot get a single byte installed that is not in Portal's own GitHub release of that tag. The two published
sums (the release body and GitHub's `digest`) guard against a damaged download, not against someone who can edit
Portal's GitHub releases; only a signed manifest, not in this version, would.

## Running as administrator

An elevated engine works only on a folder that no one but SYSTEM, the administrators and TrustedInstaller owns or
may change (`win::othersCanChange`). It reads the owner and access list of the folder and every folder in it
(grants that what the engine makes there would inherit included), and of every folder above it, none of which may
be renamed, deleted, taken over or be a link. With UAC off, or in a service, every program of the engine's own user
is as strong as the engine, so that user counts too; with UAC on, the programs it runs without elevation are not,
so it does not. A grant to any other account, a named user or a group of the domain alike, counts against.
Elsewhere it fails with `install.unsafe`, because anyone else who may change a folder could swap it for a link
between a check and a write. Without elevation the engine can do nothing its user could not, and links it finds
inside the install (junctions, symbolic links, mounted folders) are still never written, moved or deleted through.

## portal-latest.txt

Five lines. The first three are read by installers already out there and never change shape.

```
2.2.0
PortalLauncher-Setup-2.2.0.exe
<sha256 of the Setup>
portal-files.json
<sha256 of portal-files.json>
```

## releases.json, the website's copy of the release list

`https://portallauncher.com/releases.json` is used when the GitHub API fails or limits the rate (60 requests an
hour without a token). It is the GitHub API's `releases?per_page=40` answer, cut down to these fields:

```json
[ { "tag_name": "2.2.0", "draft": false, "prerelease": false, "published_at": "…", "html_url": "…", "body": "…",
    "assets": [ { "name": "portal-files.json", "size": 0, "browser_download_url": "…", "digest": "sha256:…" } ] } ]
```

It is rebuilt when the website is, so just after a release it can be behind GitHub. It is never the authority on
the newest release: when the engine uses it, it also reads `portal-latest.txt` and puts that release first when
the copy does not have it yet. Its order is GitHub's (by creation, with the `installer` pre-release among the
versions), so the engine sorts by version itself. `digest` may be `null`; the sum in the release body is then the
one used.

## portal-install.json, the installed state

In the install folder. The manifest of the installed version, plus:

```json
{ "installedAt": "…", "by": "installer", "channel": "stable",
  "index": [ { "path": "portallauncher.exe", "size": 31926784, "mtime": 134111111111111111 } ] }
```

`mtime` is the file's last write time in Windows ticks (100 ns since 1601) when it was last hashed and found
right. The next plan rehashes only files whose size or `mtime` differ. A repair ignores the index.

Files in neither the installed manifest nor the target one are never touched.

An install with no `portal-install.json` (the full installer before 2.2.0) is planned by hashing every file the
target names, and old files are removed only when the old `manifest.txt` the release zips carry names them.

## A staging folder

`stagingFor(plan)` is `<install>/.portal-update/<version>/`, on the same drive, so `apply` is renames.

- `stage.json`: the plan (from, to, the target manifest, the files to fetch and to remove), and whether every
  file is fetched and checked.
- `archive.part`: the bytes of the zip that were fetched, at their own offsets, in a sparse file.
- `chunks`: the byte ranges of the zip that have landed, as 16-byte records (start, end; little-endian). A piece
  cut off part way is written down up to where it stopped, so a resumed download carries on from that byte.
  Untrusted: every file is checked by its sha256 before it counts.
- `verified`: the index in the manifest of each file that is unpacked and checked, one per line.
- `files/<path>`: every fetched file, unpacked and checked. A file being unpacked is `<path>~0.tmp`, a name no
  manifest can use.

`<install>/.portal-update/apply.json` exists only while an apply runs. It names every move, and the size and
sha256 of each new file, which is how an undo tells a new file from an old one whatever happened to the staging
folder since. If it is there when an engine starts work on the install (plan, stage, apply, discard or
uninstall), the apply was cut off and is undone first, or finished when it had committed.

## Errors

Every error has a stable `code` (`codes::*` in the header), plain words in `message`, `retry` when trying again
later may work, and a `detail` for logs that never holds a token, a user name or a full path.
