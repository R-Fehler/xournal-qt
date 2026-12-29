# xournal-qt: vcpkg's community triplet arm64-ios (iPad and iPhone; static libraries), release only, for iOS 17, the
# oldest that Qt 6.11 runs on. See qt/docs/development/ios.md.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME iOS)
set(VCPKG_OSX_SYSROOT iphoneos)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 17.0)
# (autotools: else host and build are both aarch64-apple-darwin, and configure tries to run what it built for iOS)
set(VCPKG_MAKE_BUILD_TRIPLET "--host=aarch64-apple-ios")
set(VCPKG_BUILD_TYPE release)
