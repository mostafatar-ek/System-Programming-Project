/* v6: if, if-else chains, nested if and the dangling-else rule */
int score = 72, grade = 0, bonus = 0;
if (score >= 90) grade = 4;
else if (score >= 80) grade = 3;
else if (score >= 70) grade = 2;
else grade = 1;

// dangling else: this else belongs to the NEAREST if (score > 100)
if (score > 50)
    if (score > 100) bonus = 10;
    else bonus = 5;

float t = 1.5;
if (t * 2 == 3.0) { t = t + 1; }
