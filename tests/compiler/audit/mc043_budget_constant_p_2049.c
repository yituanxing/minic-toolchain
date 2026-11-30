/* MC-043 / MC-068: 2049 distinct mandatory-inline literal callsites.
 * GCC -O2 always inlines, so builtin_constant_p(x) is true in each call.
 * Optional clone quota exhaustion must NOT silently change that meaning.
 * Expected sum = (1 + 2049) * 2049 / 2 = 2100225.
 * Source is deliberately compact; preprocessor expands B11 to 2048 calls. */
static inline __attribute__((always_inline)) int probe(int x) {
    return __builtin_constant_p(x) ? x + 1 : x;
}
#define C(n) sum += probe((n));
#define B1(n) C(n) C((n) + 1)
#define B2(n) B1(n) B1((n) + 2)
#define B3(n) B2(n) B2((n) + 4)
#define B4(n) B3(n) B3((n) + 8)
#define B5(n) B4(n) B4((n) + 16)
#define B6(n) B5(n) B5((n) + 32)
#define B7(n) B6(n) B6((n) + 64)
#define B8(n) B7(n) B7((n) + 128)
#define B9(n) B8(n) B8((n) + 256)
#define B10(n) B9(n) B9((n) + 512)
#define B11(n) B10(n) B10((n) + 1024)
int main(void) {
    int sum = 0;
    B11(0)
    C(2048)
    return sum != 2100225;
}
