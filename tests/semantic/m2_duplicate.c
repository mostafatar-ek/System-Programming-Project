int count = 0;
float rate = 1.5;
int count = 3;          // duplicate in the same (global) scope
{
    int count = 7;      // allowed: shadows the global count in an inner scope
    count = count + 1;
    float rate = 2.0;   // allowed: shadows rate
    float rate = 3.0;   // duplicate in the same (block) scope
}
