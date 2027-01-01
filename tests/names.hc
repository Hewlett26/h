typedef struct HStr:
    int h_len
    int printf

typedef int Count

struct HList:
    HStr item
    HStr* next

string h_cat = "global"

int exit(int fputs):
    return fputs + 1

int abs(int h_mark):
    return h_mark + 1

string h_append(string h_keep, string strlen):
    return h_keep + strlen

int printf():
    return 7

int puts(int sin):
    return sin * 2

int main():
    HStr h_pool
    h_pool.h_len = 1
    h_pool.printf = 2
    HList malloc
    malloc.item = h_pool
    malloc.next = &h_pool
    Count hcl_next = 3
    int size_t = 9
    int hu_x = 4
    int x = 5
    register = 6
    int stdin = 8
    string free = "a"
    free += "b"
    print("%d %d %d\n", exit(1), abs(2), printf())
    print("%d %d\n", puts(4), malloc.next->printf + malloc.item.h_len)
    print("%s %s %s\n", h_append(free, "!"), h_cat, free)
    print("%d %d %d %d %d\n", hcl_next, hu_x, x, register, stdin + size_t)
    for y1 in range(2):
        print("%d", y1)
    goto NULL_
    NULL_:
    print(" printf h_len\n")
    return 0
