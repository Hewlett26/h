int main():
    int total = 0
    for i in range(10):
        if i == 4:
            break
        if i % 2 == 0:
            continue
        total += i
    print("break/continue: %d\n", total)
    return 0
