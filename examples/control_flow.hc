int sum_range(int limit):
    int total = 0
    for i in range(1, limit + 1):
        total += i
    return total

int main():
    int result = sum_range(10)
    if result == 55:
        print("range and if passed: %d\n", result)
    else:
        print("range and if failed\n")
    int count = 0
    while count < 3:
        count++
    do:
        count--
    while count > 2
    print("loops passed: %d\n", count)
    return 0
