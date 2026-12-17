/* v4: code written to exercise every optimization (bonus phase 5) */
int width = 4 * 8;               // constant folding
int height = width / 2;          // constant propagation, then folding
int area = width * height + 0;   // algebraic simplification (x + 0)
if (width > 10) area = area + 1; // condition folds to true: the test is removed
else area = 0;                   // dead code: can never run, removed
int total = 0, n = 3;
for (int i = 0; i < n; i++) {
    total = total + i * 1;          // algebraic (i * 1), then copy propagation
    total = total + (3 * 4 - 12);   // folds to total + 0, simplified to total = total, removed
}
