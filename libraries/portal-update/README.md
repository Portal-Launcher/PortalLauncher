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

What the engine does when the line misbehaves:

- **A line that drops** (Wi-Fi out of range, a lid shut and opened, a router starting again) is waited for: each
  range is asked for again after 0.5, 1, 2, 4, 8 and then every 15 seconds, for two minutes of waiting since the
  last byte came, and carries on from the byte it stopped at. A drop after bytes came gets its own two minutes.
  While it waits, `Progress::reconnecting` is set, and the caller shows "Waiting for the connection". After that
  the error is `network.offline` (or `network.timeout`), with `retry`.
- **A server that answers with a passing failure** (a 5xx, a 429) is asked again for about eight seconds, then
  its error comes back with `retry`: the line works, and waiting longer is the caller's to decide.
- **A range answered with other bytes** (a `Content-Range` that is not the one asked for, or gives the file
  another size) is never used: `archive.changed`, and nothing of that answer is written.
- **Certificates.** The chain of every server on the way, each redirect's too, is checked against its issuers'
  revocation lists or OCSP responders once the handshake is done and before the request goes, so a certificate
  withdrawn after a key leaked is refused (`network.tls`, "certificate revoked"). The engine checks, not WinHTTP
  (`WINHTTP_ENABLE_SSL_REVOCATION` stays off): WinHTTP's check waits as long as Windows' chain engine likes for a
  revocation server that never answers, 75 s a process on a network that drops that traffic without a word, and
  no WinHTTP timeout reaches it. The engine's check gives all the lookups of one chain 5 s together
  (`CertGetCertificateChain` with `CERT_CHAIN_REVOCATION_ACCUMULATIVE_TIMEOUT`). A chain whose answer did not come
  (a captive portal, a firewall that lets only GitHub through, the issuer's own outage) is taken, as browsers
  take it, and no chain is checked for the next ten minutes; each certificate found good or revoked is not looked
  up again (`detail::revocationVerdict`). A request whose check waited, and whose server gave up on the
  connection meanwhile (GitHub's API does after about 5 s), is made once more on a new connection. portal-update.yml proves it on the CAs' own revoked test sites, and with
  the revocation servers refused and silently dropped.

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
  character, a segment ending in a dot or a space, a Windows device name (`CON`, `NUL`, `COM0` to `COM9`, `LPT0`
  to `LPT9`, …), a `~` followed
  by a digit (an 8.3 short name such as `PORTAL~1.JSO` can be another file's second name), a path over 1,024 bytes
  or not UTF-8, the engine's own `portal-install.json` and `.portal-update/`, the installer's own copy
  `PortalLauncherInstaller.exe` (case ignored, at the top of the folder), two paths that are the same on
  Windows (case ignored), and a file where another path needs a folder. `tests/path-rules.json` is the table both
  the engine's tests and `portal-files.py selftest` check, so CI refuses whatever the engine would; CI also
  refuses any path that is not ASCII, so case folding never depends on which side folds.
- `offset`: the entry's local file header. `data`: its first compressed byte. `csize`: compressed size.
  `method`: 0 stored, 8 deflate. A client fetches `[data, data + csize)`.
- `files` is sorted by `offset`.
- Zip64 and data descriptors are fine: the fields above are what is read, never the local header's sizes.
- Only what is installed is listed. What a release keeps beside it (`PortalLauncher-Symbols-<v>.zip`, the
  Setup, `portal-files.json` and its `.sig`, `portal-latest.txt`) is not in the zip, and `portal-files.py write`
  refuses a zip that holds any of them or a symbol file (`.pdb`, `.ilk`, `.exp`).

A release from before the manifest (2.1.2 and older) is installed from its whole zip, checked against the zip's
sha256 from the release body (or GitHub's `digest`, where the API gives one; it may be `null` for older
assets); the engine then writes the manifest itself from what it unpacked. Only the zips Portal published are
taken: see "Signed manifests". Its file list is read from the zip's own central directory, by range; from a
server (or a proxy) that refuses ranges, the whole zip is fetched once into the staging folder, checked against
its sha256 and read there, and stage() then uses that copy without fetching again (`whole.sha256` beside it
names the zip).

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
sums (the release body and GitHub's `digest`) guard against a damaged download; against someone who can edit
Portal's GitHub releases, the manifest is signed.

## Signed manifests

Every release's `portal-files.json` is signed, and the engine installs nothing whose manifest Portal's key did not
sign: not from GitHub, not from the website's copy of the list, not from a mirror. Someone who can edit Portal's
GitHub releases, or who holds the token CI publishes with, still cannot get a byte installed.

- **The keys.** Two ECDSA P-256 keys, whose public halves are in the engine (`src/manifest-keys.h`, 64 bytes
  X ‖ Y in hex each). The first signs every release: its private half is `PORTAL_MANIFEST_KEY`, a secret of the
  repository's `Manifest` environment alone, which only a tag x.y.z may deploy to (`[0-9]*.[0-9]*.[0-9]*`);
  `release.yml`'s `create_release` is the one job that deploys to it, so no other workflow, branch or pull
  request can read the key. (The `Release` environment, which holds the code-signing login, is not limited to
  tags: the installer's own signing runs from `main`.) The second key is the backup, never on GitHub.
  `tools/dev/make-manifest-keys.ps1` set up the environment, made both keys, set the secret without printing it,
  wrote the backup's private half to a new file of the owner's choosing, readable by them alone, and wrote
  `manifest-keys.h` (bd3e3b084, Portal's own keys).
- **No approval per release, by the owner's choice.** The environment has the tag rule and no required
  reviewer (the script's `-NoReviewer`), so a tag x.y.z pushed by anyone with write access to the repository is
  built, signed and published with no one asked. Who may push such a tag is who may sign a release.
- **Which tags are signed.** The environment's rule also lets `1.2.3-x` and `1.2.3.4` deploy, so `release.yml`
  checks the tag itself (`manifest-keys.py check-tag`), before its build and again before signing: `x.y.z`, or an
  early version for testers, `x.y.z-<test>.N`, where `<test>` is one lowercase word of 2 to 20 letters such as
  `beta` or `worlds`, numbers without leading zeros, and nothing else. `PORTAL_MANIFEST_KEY` is a secret of `Manifest` alone, not of the repository or the organisation.
- **Accepted risk: a key cannot be revoked.** The installer is one exe that never changes, and every engine out
  there trusts exactly the two keys it was built with. A leaked primary key cannot be taken back from them:
  whoever holds it can sign a manifest every one of them installs, until each has updated to an engine that no
  longer trusts it. The backup key is the only way back: a release signed by it (with a new engine whose first key
  is new and which no longer holds the leaked one) installs everywhere, and from then on that engine is safe; the
  frozen installer still trusts the leaked key for a fresh install, until a new installer is published. If both
  keys are lost, no installed Portal can ever update again. So: the primary lives only in the environment's
  secret, the backup only where its owner keeps it (never on GitHub or in CI), and neither is in a checkout.
- **The signature.** `portal-files.json.sig`, published beside the manifest at
  `releases/download/<tag>/portal-files.json.sig`: one or more lines, each the hex of an ECDSA P-256 signature
  (r ‖ s, 32 bytes each, as BCrypt gives it) of the SHA-256 of the manifest's exact bytes. Any one line, by
  either key, will do, so a release can be signed by both while keys change; the engine reads at most 8 lines
  and 16 KB. `release.yml` signs with `.github/scripts/manifest-keys.py sign`, which first checks the secret is
  the private half of the engine's first key, then checks the signature as the engine will.
- **Refused** with `codes::untrusted` and nothing fetched but the manifest: a manifest with no `.sig` (404), a
  `.sig` none of whose lines is a good signature of those bytes by either key. A `.sig` the server does not
  answer (5xx, a timeout) is a failure to try again, as for any other file.
- **Releases from before signing** (2.1.2 and older, which have no manifest at all) are taken only when their tag,
  zip size and zip sha256 are on the engine's own list of the zips Portal published (`src/trust.cpp`
  `kUnsigned`, read from the releases themselves). Any other release without a manifest is not listed by
  `releases()` and is refused by `plan()`. Nothing is ever added to that list: every release from 2.2.0 on has a
  manifest and is signed.
- **The tests' keys.** `manifest-keys.h` held the tests' own keys (`kTestManifestKeys = true`), whose private
  halves are in `tests/keys/`, until Portal's own went in. Should they ever come back, nothing built with them
  can be published: `release.yml` stops before its build (`manifest-keys.py require-real`), and the CMake option
  `PORTAL_UPDATE_REQUIRE_REAL_KEYS` makes the engine's own build stop. Both look at the keys themselves, not only
  at the flag: a `kTestManifestKeys = false` set by hand with a test key still in `kManifestKeys` stops every
  build of the engine (a `static_assert` in `src/trust.cpp`), and `require-real` compares the keys with
  `kTestKeys` and `tests/keys/*.pub`. `portal-update.yml` proves all three on every change: the repository's
  header passes and builds, and a copy with the tests' keys put back, with or without the flag, is refused.
  Every workflow that publishes a program with the engine in it must do one of the two. The tests, and a test build of a program (the CMake option
  `PORTAL_UPDATE_TEST_KEYS`), always take the tests' keys (`kTestKeys`), whatever `manifest-keys.h` holds, so
  the fake releases they serve are signed by `tests/fixtures.cpp` as `release.yml` signs real ones; such a build
  also takes any release from before signing, as the fake ones are. A program built that way must never be
  published, and one built with `PORTAL_UPDATE_REQUIRE_REAL_KEYS` cannot be built that way. Every program with
  a test build of the engine in it (`PORTAL_UPDATE_TEST_KEYS` or `PORTAL_UPDATE_TEST_HOOKS`) holds the ASCII
  string `PORTAL-UPDATE-TEST-BUILD`, whatever part of the engine it uses: it is read by `testHooks()`, which the
  folder guard of every engine call reaches. No other build holds it. `release.yml` refuses a release when any
  `.exe` or `.dll` in the Windows zip or in the Setup (unpacked with 7z) holds it or one of the installer's test
  hooks (`.github/scripts/check-test-marks.py`); `PortalUpdate.exe` ships from the launcher's build, so that is
  the check of its bytes.

## Running as administrator

An elevated engine works only on a folder that no one but SYSTEM, the administrators and TrustedInstaller owns or
may change (`win::othersCanChange`). It reads the owner and access list (grants that what the engine makes there
would inherit included) of the folders it writes in: the install folder; every folder of `.portal-update`; every
folder on the way to a file of the installed release (`portal-install.json`, or `manifest.txt` before 2.2.0), of
an apply that was cut off (its journals) and of the release being planned or applied. A folder no manifest names
(a person's instances and worlds, however many) is not read, as nothing is written there. Every folder above the
install folder is read too, and none may be renamed, deleted, taken over or be a link. With UAC off, or in a service, every program of the engine's own user
is as strong as the engine, so that user counts too; with UAC on, the programs it runs without elevation are not,
so it does not. A grant to any other account, a named user or a group of the domain alike, counts against.
Elsewhere it fails with `install.unsafe`, because anyone else who may change a folder could swap it for a link
between a check and a write. Without elevation the engine can do nothing its user could not, and links it finds
inside the install (junctions, symbolic links, mounted folders) are still never written, moved or deleted through.
`plan()` makes the same check of the release it plans, so a folder that would be refused is said before anything
is downloaded.

## portal-latest.txt

Five lines. The first three are read by installers already out there and never change shape.

```
2.2.0
PortalLauncher-Setup-2.2.0.exe
<sha256 of the Setup>
portal-files.json
<sha256 of portal-files.json>
```

The manifest's signature is not a sixth line here but a file of its own, `portal-files.json.sig`, beside the
manifest in every release: an engine checks it for any version it installs (an older one, a repair), which
`portal-latest.txt`, of the latest release only, could not give.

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
- `archive.part`: the bytes of the zip that were fetched, at their own offsets, in a sparse file. On a drive
  that cannot keep a file sparse (FAT32, exFAT) it takes the whole zip's size at once, and the free space it
  needs is counted that way.
- `whole.sha256`: only when `plan()` fetched the whole zip from a server that refuses ranges: the sha256 of the
  zip in `archive.part`, so that `stage()` keeps it.
- `chunks`: the byte ranges of the zip that have landed, as 16-byte records (start, end; little-endian). A piece
  cut off part way is written down up to where it stopped, so a resumed download carries on from that byte.
  Untrusted: every file is checked by its sha256 before it counts.
- `verified`: the index in the manifest of each file that is unpacked and checked, one per line.
- `files/<path>`: every fetched file, unpacked and checked. A file being unpacked is `<path>~0.tmp`, a name no
  manifest can use.

`<install>/.portal-update/apply.json` exists only while an apply runs. It names every move, and the size and
sha256 of each new file, which is how an undo tells a new file from an old one whatever happened to the staging
folder since. If it is there when an engine starts work on the install (plan, stage, apply, discard or
uninstall), the apply was cut off and is undone first, or finished when it had committed. An undo that is
itself cut off is safe the same way: the next engine looks again at where each file is.

`apply()` applies only to the install the plan was made of: the same installed version (a plan of a folder with
nothing of Portal's in it needs that folder to still have no `portal-install.json` and no Portal), and every file
the plan keeps as it is still at the size and modified time the plan saw. A kept file whose time alone moved is
hashed again and kept when it is still the target's (on FAT32 and exFAT, which keep local time, a change of
daylight saving moves every file by an hour). Anything else is `staging.bad`, with `retry`: the next plan sees
what is there now.

`settle()` does that on its own, and nothing else: no network, no install needed. It also removes
`.portal-update/backup` when no `apply.json` goes with it (a clean-up cut off after the apply finished). The
installer calls it first in every mode, so whatever it shows next is the folder as it really is; it is safe on a
folder that does not exist, an empty one, or one that holds nothing but that backup.

## Errors

Every error has a stable `code` (`codes::*` in the header), plain words in `message`, `retry` when trying again
later may work, and a `detail` for logs that never holds a token, a user name or a full path.
