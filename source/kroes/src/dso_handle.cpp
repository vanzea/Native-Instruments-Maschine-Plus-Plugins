// Without this, the destructors of the plug-in's statics (the library, the engine's print cache) would be registered
// for the host's exit rather than for the plug-in's unloading, and run after the plug-in's code is gone: a crash when
// the host quits. The zig build links no crtbeginS.o, which normally provides __dso_handle; here it is, and the
// statics are destroyed when the plug-in is unloaded. (Only compiled for the zig build.)
extern "C" {
__attribute__((visibility("hidden"))) void* __dso_handle = &__dso_handle;
void __cxa_finalize(void*);
__attribute__((destructor)) static void kroes_run_static_destructors() { __cxa_finalize(__dso_handle); }
}
