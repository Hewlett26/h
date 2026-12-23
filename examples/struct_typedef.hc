typedef struct Point:
    int x
    int y

int main():
    Point point
    point.x = 4
    point.y = 8
    print("point: %d, %d\n", point.x, point.y)
    return 0
