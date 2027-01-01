# QtKeychain (vendored)

Keeps a secret in the system's own store: Windows' Credential Manager, the Keychain of macOS and iOS, on Linux what desktops
offer (the Secret Service by libsecret, KWallet by D-Bus), on Android the app's settings, encrypted with a key of the Android
Keystore. For the logins of git servers (`qt/src/app/LoginStore.*`, [git.md](../../docs/features/git.md)).

- Upstream: https://github.com/frankosterfeld/qtkeychain
- Version: 0.18.0.
- Files: of `qtkeychain/` those of the platforms above, and `COPYING`, copied unchanged. Built by `qt/cmake/XqtKeychain.cmake`, not by
  its own CMake files (translations, a shared library and an export header are not needed).
- Its way to keep a secret in plain text where there is no store (`insecureFallback`) is never used.
- License: BSD, 2 or 3 clauses (`COPYING`).
