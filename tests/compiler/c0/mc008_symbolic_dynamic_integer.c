/* Scoped MC-008 architecture test: a symbolic pointer candidate must coexist
 * with an unrelated dynamic integer parameter. Core's caller trace is gated
 * by the native matrix. The GNU-immediate MachineIR gap remains a separate
 * known fail in tests/compiler/audit/. */
static int mc008_object = 7;

__attribute__((always_inline)) static inline int
mc008_leaf(int *key, int dynamic) {
    return *key + dynamic;
}

static int mc008_wrapper(int dynamic) {
    return mc008_leaf(&mc008_object, dynamic);
}

int main(void) {
    return mc008_wrapper(5) != 12 ||
           mc008_wrapper(1) != 8;
}
