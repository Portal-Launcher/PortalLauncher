# The tests' own manifest keys

Throwaway ECDSA P-256 keys for the engine's tests: `primary` and `backup` are what a test build of the
engine trusts (`kTestKeys` in `src/manifest-keys.h`), `stranger` is a key no engine trusts. They are public on
purpose and sign nothing real: Portal's own keys are made by `tools/dev/make-manifest-keys.ps1`, and nothing
built while `kTestManifestKeys` is true may be published. `*.pub` is each public key, X || Y in hex.
