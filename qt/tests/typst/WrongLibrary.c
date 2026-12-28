/* A library of another version of the app, for LibraryTest: only its number is asked for. */
#if defined(_WIN32)
__declspec(dllexport)
#endif
unsigned int xqt_rust_abi_version(void);
unsigned int xqt_rust_abi_version(void) { return 999; }
