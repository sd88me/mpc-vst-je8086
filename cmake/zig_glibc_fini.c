/* Link this object only when the Zig glibc link omits the standard C++
 * shared-library finalizer. GCC's normal shared link already installs it. */
extern void *__dso_handle __attribute__((visibility("hidden")));
extern void __cxa_finalize(void *);

__attribute__((destructor)) static void finalize_cpp_static_storage(void) {
    __cxa_finalize(&__dso_handle);
}
