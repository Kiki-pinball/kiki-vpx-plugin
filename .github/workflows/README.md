# Plugin CI

Pushes to `main` and manual runs of `build.yml` produce packages on Linux
x64 and Windows UCRT64. Documentation-only pushes are excluded. Linux ARM64
and, on manual dispatch, macOS ARM64 run the standalone plugin CPU policy
test. These jobs do not produce plugin packages.

For Windows alone, dispatch `dev-windows.yml` from `main`. Its checkout
also selects `main`.

```sh
gh workflow run dev-windows.yml --repo Kiki-pinball/kiki-vpx-plugin --ref main
```

The plugin does not pin kiki. A public release pairs the two in kiki's `release.lock.json`, which names the plugin commit, and kiki's release workflow builds that pair. These workflows build against the head of kiki `main`: `build.yml` resolves it once in its `source` job so every job uses the same commit, and `dev-windows.yml` reads it from its checkout. Each workflow stages the SDK from that one kiki checkout (with its complete history) and configures the plugin with that commit's runtime revision, the newest commit that changed a runtime input, as `expected_sdk_revision` (`python -B tools/runtime_revision.py` in kiki prints it; the SDK and the runtime's embedded identity name it), so configure and `tools/compose_bundle.py` reject an SDK staged from any other revision, both with the check the SDK carries (`cmake/KikiSdk.cmake`). Staging verifies its origin, source revision and clean working tree.

Only checksum-verified dependency archives are cached under
`external/<platform>/archives/`. Keys include the archive manifest, verification
helper and staging recipe. Runtime source, runtime builds and extracted
dependencies are rebuilt rather than restored from the old caches.

Each package job requires runtime FFmpeg media support and staged topper FFmpeg,
runs the Python staging tests and plugin CTest suite, and packages the validated
bundle. OpenH264 is not supplied. `KIKI-SOURCE.txt` sits under `docs/`, preserving
the package's two roots (`kiki/` and `docs/`); CI never adds files to the
allowlisted, hashed bundle after validation. Artifacts remain workflow downloads; these jobs do not publish
releases or install a cabinet package.

## Access to kiki

While kiki is private, give the plugin its own read-only deploy key on
`Kiki-pinball/kiki`. Store the private half as the `KIKI_READ_KEY` Actions
repository secret on `Kiki-pinball/kiki-vpx-plugin`. Both workflows pass it
only to the kiki checkout on `main` in the private plugin repository.
The checkout disables credential persistence.

Once kiki is public, remove the plugin's `KIKI_READ_KEY` and its matching
deploy key on kiki. With no key, checkout uses the default GitHub Actions
token. Verify a fresh build before making the plugin public.
