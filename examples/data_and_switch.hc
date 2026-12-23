struct Point:
    int x
    int y

int main():
    struct Point point
    point.x = 12
    point.y = 30
    int values[3] = {2, 4, 6}
    int chosen = values[1]
    switch (chosen):
        case 2:
            print("two\n")
        case 4:
            print("four: %d\n", point.x + point.y)
            fallthrough
        default:
            print("default\n")
    return 0
