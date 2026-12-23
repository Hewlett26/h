struct Point:
    int x
    int y

int main():
    struct Point point
    struct Point *pointer = &point
    pointer->x = 7
    pointer->y = 9
    print("pointer member: %d\n", pointer->x + pointer->y)
    return 0
