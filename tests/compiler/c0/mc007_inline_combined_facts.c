/* Scoped MC-007 architecture test: a shared FunctionBody CALL must select
 * independently combined pointer-symbol and integer clone identities.
 * The separate GNU-immediate MachineIR acceptance gap is preserved in
 * tests/compiler/audit/mc007_inline_combined_facts_gnu_immediate_gap.c. */
static int mc007_a = 3;
static int mc007_b = 7;

__attribute__((always_inline)) static inline int
mc007_leaf(int *key, int value) {
    return *key + value;
}

__attribute__((always_inline)) static inline int
mc007_mid(int *key, int value) {
    return mc007_leaf(key, value);
}

int main(void) {
    return mc007_mid(&mc007_a, 1) != 4 ||
           mc007_mid(&mc007_b, 2) != 9;
}
