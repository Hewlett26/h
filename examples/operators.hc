int main():
    int value = 5
    int positive = +value
    int mask = value & 3
    int shifted = mask << 2
    char letter = 'H'
    double ratio = 2.5
    value++
    --value
    if !false:
        print("operators: %c %.1f %d %d %d\n", letter, ratio, positive, mask, shifted)
    return 0
