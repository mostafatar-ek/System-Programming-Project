/* v2: for loops (nested), blocks, i++ update, declaration in the for header */
int sum = 0, n = 5;
int i;
for (i = 1; i <= n; i++) {
    sum = sum + i * i;
}
int product = 1;
for (int j = 1; j < 4; j = j + 1) {
    for (int k = 0; k < 2; k++)
        product = product * 2;
}
