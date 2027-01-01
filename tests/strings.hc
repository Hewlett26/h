typedef struct User:
    string name
    int age

string banner = "H"
string title = banner + "-title"
string copyTitle = title

string greet(string name):
    return "Hello, " + name + "!"

string repeat(string s, int n):
    string out
    for i in range(n):
        out += s
    return out

string identity(string s):
    return s

string reassigned(string s):
    s = s + "?"
    s += "?"
    return s

string countdown(int n):
    if n == 0:
        return ""
    return "*" + countdown(n - 1)

void relabel(User* user, string name):
    user->name = name + " II"

void overwrite(string* target, string value):
    *target = value + "-via-pointer"

string jumps(int n):
    int i = 0
    again:
    string part = "g"
    part += "!"
    i++
    if i < n:
        goto again
    if n > 0:
        goto done
    string skipped = "never"
    print("%s\n", skipped)
    done:
    return part + "[" + skipped + "]"

int main():
    print("%s %s\n", title, copyTitle)
    print("%s %s\n", jumps(100000), jumps(0))
    print("%d %d %d %d\n", "apple" < "b", "10" < "9", "ab" > "a", "" <= "")
    print("%d %d\n", "Z" < "a", "same" >= "same")
    string a = "foo"
    string b = "bar"
    print("%s\n", a + b + a + b)
    print("%d %d %d\n", a == "foo", a != b, a + b == "foobar")
    print("%d %d %d\n", a.length, (a + b).length, "".length)
    string empty
    print("[%s] %d %d\n", empty + "" + empty, empty == "", empty.length)
    string copy = a
    copy += "!"
    print("%s %s\n", a, copy)
    a = a
    a += a
    print("%s %d\n", a, a.length)
    print("%s\n", greet(identity(greet(b))))
    print("%s %s\n", reassigned(b), b)
    print("%s\n", countdown(5))
    print("%d\n", repeat("ab", 50000).length)
    for i in range(20000):
        string temp = greet("loop") + repeat("x", 3)
        if i == 19999:
            print("%s\n", temp)
        if temp.length == 0:
            break
        continue
    banner += "-lang"
    banner = banner + "!"
    print("%s\n", banner)
    User user
    user.name = greet("field")
    user.age = 1
    User clone = user
    user.name += " changed"
    print("%s | %s\n", user.name, clone.name)
    relabel(&user, a)
    print("%s\n", user.name)
    string list[3] = {a + "1", "two", repeat("3", 3)}
    list[1] = list[0] + list[2]
    list[1] += "."
    print("%s %s %s\n", list[0], list[1], list[2])
    string aliased = "base" + ""
    string* pointer = &aliased
    overwrite(pointer, aliased)
    aliased += "-more"
    print("%s\n", aliased)
    switch 1:
        case 1:
            string inside = greet("switch")
            print("%s\n", inside)
    string first = input()
    string second = input()
    string third = input()
    string fourth = input("prompt> ")
    print("%d [%s] [%s] %d\n", first.length, second, third + "", fourth.length)
    print("%d %s\n", first == repeat("z", 5000), greet(second))
    return 0
