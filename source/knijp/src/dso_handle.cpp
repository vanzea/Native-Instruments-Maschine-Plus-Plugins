// The zig/lld toolchain used for the old-glibc build does not link crtbeginS.o, so a shared
// library gets no usable __dso_handle and nothing runs its static destructors on dlclose().
// Without this, destructors registered via __cxa_atexit would fire at host exit, after the
// plug-in has been unloaded, and crash the host. Only compiled for the zig build.
extern "C" {
__attribute__ ((visibility ("hidden"))) void* __dso_handle = &__dso_handle;
void __cxa_finalize (void*);
__attribute__ ((destructor)) static void slagwerk_run_static_destructors () { __cxa_finalize (__dso_handle); }
}
