/* block comment
   spanning lines */
struct Node:
    int v
    Node* next
    string label

int abs(int x):
    // comment as the first line of a block

    return x + 1

int main():
    // another one

    x = "in"
    x += "ferred"
    y = 5
    z = 2.5
    c = 'q'
    print("%s %d %.1f %c\n", x, y, z, c)
    Node n
    n.next = &n
    n.v = 3
    p = &n
    print("%d [%s] %d\n", p->next->v, n.label, n.label.length)
    int register = 1
    int auto = 2
    print("%d %d\n", register + auto, abs(2))
    for i in range(2147483645, 2147483647, 5):
        print("%d ", i)
    for j in range(-2147483646, -2147483647, -5):
        print("%d ", j)
    int total
    for k in range(10):
        if k == 3:
            continue
        total += k
    print("%d\n", total) /* trailing */
    print("// not a comment /* either */\n")
    return 0
