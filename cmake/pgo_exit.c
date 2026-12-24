/* Linked into training builds only (LAMBO_PGO=generate). The port ends with
 * _Exit, which skips the atexit handler that writes the profile. The linker's
 * --wrap option sends those calls here, so no shipped source changes. */
void __gcov_dump(void);
__attribute__((noreturn)) void __real__Exit(int code);

__attribute__((noreturn)) void __wrap__Exit(int code) {
    __gcov_dump();
    __real__Exit(code);
}
