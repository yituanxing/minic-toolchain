/* Known acceptance gap: GCC -O2 accepts this valid GNU inline-asm input;
 * MiniC x86-64 -S selects the correct clone but still rejects its .balign
 * source-ASM template in Typed MachineIR (verified CI #46280894860).
 * This is not an instance-index failure. Preserve verbatim as a repro;
 * do not pretend that moving this test proves its GNU-asm behavior passes. */
/* MC-007: two callers of one shared FunctionBody need independent integer
 * and symbolic entry facts. GNU compile-time i operands require BOTH. */
static int mc007_a = 3;
static int mc007_b = 7;

__attribute__((always_inline)) static inline int
mc007_leaf(int *key, int immediate) {
    __asm__ __volatile__(".balign 8" : : "i"(key), "i"(immediate));
    return *key + immediate;
}

__attribute__((always_inline)) static inline int
mc007_mid(int *key, int immediate) {
    return mc007_leaf(key, immediate);
}

int main(void) {
    return mc007_mid(&mc007_a, 1) != 4 ||
           mc007_mid(&mc007_b, 2) != 9;
}
