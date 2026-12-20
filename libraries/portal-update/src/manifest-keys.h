// SPDX-License-Identifier: GPL-3.0-only
// The public keys that sign every release's portal-files.json (README.md, "Signed manifests"): ECDSA P-256, each
// the 64 bytes X || Y in hex. The first signs every release; the second is kept offline, for the day the first is
// lost or leaked. tools/dev/make-manifest-keys.ps1 writes kManifestKeys and kTestManifestKeys; nothing else should.
#pragma once

#include <string_view>

namespace portal::update::detail {

/// True while kManifestKeys are the tests' own keys, whose private halves are in the repository (tests/keys/):
/// anyone could sign with them. release.yml refuses to publish a release built with them, and so must any workflow
/// that publishes a program with the engine in it (`manifest-keys.py require-real`, or the CMake option
/// PORTAL_UPDATE_REQUIRE_REAL_KEYS).
inline constexpr bool kTestManifestKeys = false;

inline constexpr std::string_view kManifestKeys[2] = {
    "1557912849b8dbe932045d5d0186b9dde64756184b05dde8bb76cbee96f5cc03638784fe22baac344ba30d4448f4aaa28351e571e994c4b338ac0e9c54a17d7a",
    "4d4ae60d13374bc3355fbc3a7185a960a2d83739a2caa674881709782788ddc75bc696e61bb3abef38b821be19107e533428eb493e929de8296dac5a966cda71",
};

/// The tests' own keys (tests/keys/primary.pem and backup.pem), for ever: what a test build of a program takes in
/// place of kManifestKeys (the CMake option PORTAL_UPDATE_TEST_KEYS), so it installs the fake releases the tests
/// serve. Never in a program that is published.
inline constexpr std::string_view kTestKeys[2] = {
    "1ea559360dfecd7769b53839a7292f5f9aa3da3cae0e4b28128f2dac4f183d9f62e86bf6023cd4920089d549eff18b1fa694a70982573c5555a4ea3c49b2333d",
    "be36a9cdb571e30405a94bdf4288a0ed3b09888be5244d152827e211c02857563de01b66925534bd4d53e8361d1144f6aedffa58fad63c20d5242685db49e617",
};

}  // namespace portal::update::detail
