/* v3: int/float mixing - implicit int-to-float widening */
int count = 3;
float total = 0.0, avg;
float price = 9.75;
total = price * count;      // count is widened to float
avg = total / count;
float half = count / 2;     // integer division (1), then widened to 1.0
total = -total + 0.5;
