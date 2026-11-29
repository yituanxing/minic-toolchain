/* Valid GNU C: mandatory inlining preserves the caller's frame identity.
 * Expected: GCC -O2 returns 0; a MiniC out-of-line clone returns nonzero.
 * This is an intentionally failing audit oracle, NOT a passing smoke test.
 * Do not mask it by removing the always_inline attribute or using GCC O0. */
__attribute__((always_inline)) static inline void *probe_frame(int x) {
    (void)x;
    return __builtin_return_address(0);
}
int main(void) {
    return probe_frame(0) != __builtin_return_address(0);
}
