/* Exceed the 2048 optional integer-specialization budget. */
static inline int tiny(int x) { return x & 1; }
#define C(n) sum += tiny(n);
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
    C(2049)
    return sum != 1025;
}
