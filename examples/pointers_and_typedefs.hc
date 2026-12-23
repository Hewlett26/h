typedef int Number

int main():
    Number value = 10
    int *pointer = &value
    *pointer = *pointer + 5
    print("pointer result: %d\n", value)
    return 0
