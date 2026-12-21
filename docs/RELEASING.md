# Releasing

All builds come from `.github/workflows/build.yml`. Every run builds and tests Windows, Linux and Android; what happens next depends on how the run started.

| Channel | How it starts | Tag | GitHub release |
| --- | --- | --- | --- |
| Beta | Every push to `main` | `v0.34.0-beta.3` | Prerelease |
| Alpha | **Run workflow** by hand, channel `alpha`, from any branch | `v0.34.0-alpha.4` | Prerelease |
| Stable | **Run workflow** by hand, channel `stable`, from `main` | `v0.34.0` | Latest |
| (none) | Pull request | none | none |

## Versions

`scripts/release_version.py` computes every version from the existing tags (its tests are `tests/release_version_tests.py`, run by CTest):

- **Prereleases** target the next stable minor version: after `v0.33.0`, betas and alphas are `v0.34.0-beta.N` and `v0.34.0-alpha.N`. Alpha and beta share one counter, so `N` always grows.
- **Stable** bumps the latest stable tag by the chosen `bump` input (`minor` by default, or `patch` or `major`).
- **`VERSION`** is a floor. Raise it (for example to `1.0.0`) to jump ahead; otherwise leave it alone.
- Re-running a workflow on a commit that already has a tag for that channel reuses the tag instead of making a new one.

The Android `versionCode` is `major × 100,000,000 + minor × 100,000 + patch × 1,000 + build`, where `build` is the prerelease number or 999 for stable. Every prerelease therefore installs over the one before it, and the stable release installs over all of its prereleases. A stable **patch** release (`v0.33.1`) has a lower code than betas already out for `v0.34.0`, so beta testers simply wait for `v0.34.0`.

## Making a release

1. Make sure the latest beta from `main` works (check its CI run and try the build).
2. On GitHub, open **Actions**, then **Builds and releases**, then **Run workflow**.
3. Choose branch `main`, channel `stable`, and the bump, then run it.

For an alpha, choose your branch and channel `alpha`. The release notes list the commits since the previous release of any channel (since the previous stable for stable releases).

Only the newest 5 betas and the newest 5 alphas are kept. Older ones are deleted together with their tags. The counter only needs the newest tag, so numbers keep growing (after `beta.7` comes `beta.8`, even once `beta.1` and `beta.2` are gone).

## Assets

Each release has the Windows installer (`*-windows-x64-setup.exe`, CPack NSIS) and portable ZIP, the Linux ZIP, the Android APK, and `SHA256SUMS.txt`. `install.sh` installs the latest stable on Linux, or the newest beta with `--beta`.

## Android signing key

Android only installs an update when it is signed with the same key as the installed app, so CI signs every APK with one release key. Releases were reset on 2026-12-20 and restarted at v0.1.0. APKs from before the reset were signed with a different key, so users must uninstall those once before installing a newer one.

The key is stored in repository secrets:

| Secret | Value |
| --- | --- |
| `ANDROID_KEYSTORE_BASE64` | The keystore file, base64 encoded |
| `ANDROID_KEYSTORE_PASSWORD` | Keystore password |
| `ANDROID_KEY_ALIAS` | Key alias |
| `ANDROID_KEY_PASSWORD` | Key password |

Create the key once and keep a backup outside the repository. If it is lost, every user has to uninstall before they can update.

```sh
keytool -genkeypair -v -keystore native-spotify-release.jks -alias native-spotify \
    -keyalg RSA -keysize 4096 -validity 10000
gh secret set ANDROID_KEYSTORE_BASE64 < <(base64 -w0 native-spotify-release.jks)
gh secret set ANDROID_KEYSTORE_PASSWORD
gh secret set ANDROID_KEY_ALIAS --body native-spotify
gh secret set ANDROID_KEY_PASSWORD
```

Without the secrets the workflow still publishes, but with a warning: the APK is signed with the runner's throwaway debug key and will not install over earlier APKs.

## Not done yet

- Windows builds are not code-signed, so SmartScreen warns on first run.
- No package-manager listings yet (winget, AUR, Flathub, F-Droid).
