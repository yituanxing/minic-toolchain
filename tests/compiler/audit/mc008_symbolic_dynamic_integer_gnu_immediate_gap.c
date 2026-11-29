/* Known acceptance gap: GCC -O2 accepts this valid GNU inline-asm input;
 * MiniC x86-64 -S selects the correct clone but still rejects its .balign
 * source-ASM template in Typed MachineIR (verified CI #46280894860).
 * This is not an instance-index failure. Preserve verbatim as a repro;
 * do not pretend that moving this test proves its GNU-asm behavior passes. */
/* MC-008: a pointer formal is used by a GNU immediate operand, but the
 * unrelated integer formal is a perfectly legal runtime value. */
static int mc008_object = 7;

__attribute__((always_inline)) static inline int
mc008_leaf(int *key, int dynamic) {
    __asm__ __volatile__(".balign 8" : : "i"(key));
    return *key + dynamic;
}

static int mc008_wrapper(int dynamic) {
    return mc008_leaf(&mc008_object, dynamic);
}

int main(void) {
    return mc008_wrapper(5) != 12 ||
           mc008_wrapper(1) != 8;
}
