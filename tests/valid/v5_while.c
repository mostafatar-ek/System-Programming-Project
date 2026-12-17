/* v5: while loops - integer square root and digit sum */
int n = 50, root = 0;
while ((root + 1) * (root + 1) <= n) {
    root++;
}
int x = 1234, digits = 0;
while (x > 0) {
    digits = digits + x % 10;
    x = x / 10;
}
