<p align="center">
<img src="logo.png" alt="H programming language logo" width="180">
</p>
<p align="center">
<b>A little less C, a little more H.</b>
</p>
H is a small compiled programming language I'm building because I like what C can do, but want the code to be simpler to write.

H uses indentation for blocks, so you can leave the semicolons and curly braces behind. It has its own compiler, HCl, which currently translates H into C. GCC or Clang then builds the program.

H is early work. Things are changing, and not every planned feature is ready yet.

## A quick look

```h
int main():
    for i in range(10):
        if i % 2 == 0:
            print("%d\n", i)
        else:
            continue
    return 0
```

## Build HCl

You'll need:

- A C11 compiler, such as GCC or Clang
- GNU Make
- Linux or another POSIX system

On Arch Linux, the usual build tools are available in `base-devel`:

```bash
sudo pacman -S --needed base-devel
```

Build the compiler from the project directory:

```bash
make
```

HCl will be created at `build/hcl`.

## Compile a program

```bash
./build/hcl examples/hello.hc
```

That creates an executable called `examples/hello`. Run it with:

```bash
./examples/hello
```

Or compile and run in one go:

```bash
./build/hcl --run examples/hello.hc
```

You can choose which C compiler HCl uses:

```bash
./build/hcl --cc gcc examples/hello.hc
./build/hcl --cc clang examples/hello.hc
```

You can also set `HCC=gcc` or `HCC=clang` in your environment.

## A few things H can do

- Functions, parameters and return values
- Typed variables and type aliases
- Integer, floating-point, character, boolean and string values
- Pointers and pointer operations
- Fixed-size arrays and array initializers
- Structs, fields and pointer member access
- Arithmetic, comparison, logical and bitwise operators
- `if`, `elif`, `else`, `while` and `do ... while`
- `for` loops using `range(...)`
- `break`, `continue`, `switch`, `goto` and labels
- Recursion and function calls
- `print()` with C-style format strings
- `input()` with an optional prompt
- C preprocessor directives, including `#include`

The examples directory has small programs showing these features.

## Using C headers

HCl passes preprocessor directives such as `#include <stdint.h>` through to the generated C code. The C compiler processes the header. H also recognises several common fixed-width integer types, so this works:

```h
#include <stdint.h>

int main():
    uint32_t value = 42
    print("value: %u\n", value)
    return 0
```

Quoted headers next to an H source file are also searched when compiling.

This is the beginning of C interoperability, not the whole thing. H does not yet read arbitrary C header declarations into its own type checker. Calling functions or using custom types declared only in a C header may therefore need additional H declarations or compiler support that is not in this version.

## Strings

`+`, `+=`, `==`, `!=` and `.length` (in bytes) work, and `input()` returns a new string each time.

Built strings held by local variables and parameters are freed automatically. Strings stored in struct fields, array elements or through pointers live until the program exits. Strings can be ordered with `<`, `<=`, `>` and `>=`; this is byte-by-byte dictionary order, as with C `strcmp`. Global strings can be initialized with expressions, evaluated when `main` starts (global string arrays need literals). C code must not keep a string pointer after its H owner has gone.

In the generated C, names declared in H (except `main`) get an `hu_` prefix so they cannot clash with C. C code in your own headers cannot refer to them by their plain names.

## Current limits

- `for` loops currently work with `range(...)`, not arbitrary collections.
- List literals and automatic collection iteration are not implemented.
- `try/catch` is not implemented.
- Strings cannot contain embedded NUL characters.
- Arrays cannot be passed directly to pointer parameters.
- C header declarations are not automatically imported into H's semantic analysis.
- `--run` does not forward command-line arguments to the compiled program.
- The compiler driver currently uses POSIX process and file APIs. Windows is not supported by this version.

Unsupported constructs should produce an error instead of being silently ignored.

## Benchmarks against C

H aims to provide the performance of C while offering a simpler syntax. To get an initial idea of how the two compare, I ran an integer arithmetic benchmark in both languages.

### Benchmark

Both programs execute 50 million iterations of the same arithmetic operation:

```c
x = (x * 251 + i % 997) % 65521;
```

The final checksum was `27454` in both programs.

### Results

Seven runs were performed on the same machine, alternating between C and H.

| Run | C (real) | H (real) |
|---:|---:|---:|
| 1 | 0.440s | 0.439s |
| 2 | 0.439s | 0.439s |
| 3 | 0.439s | 0.438s |
| 4 | 0.446s | 0.448s |
| 5 | 0.442s | 0.440s |
| 6 | 0.440s | 0.440s |
| 7 | 0.439s | 0.439s |
| **Average** | **0.4407s** | **0.4404s** |

### Conclusion

In this benchmark, H achieved execution times effectively identical to C, with both producing the same checksum.

This is an encouraging result for H's first release. Since H currently compiles through a C backend, the generated C benefits from the underlying C compiler's optimisations.

**Note:** This is an initial benchmark, not a comprehensive performance evaluation. The exact compiler optimisation flags used by H's backend were not recorded, so the results should not be interpreted as a definitive apples-to-apples comparison. More benchmarks covering floating-point arithmetic, arrays, function calls and other workloads are needed.

## Tests

Run the examples with:

```bash
make test
```

To build HCl and compile the generated C with Clang:

```bash
make clean
make CC=clang test
```

The test suite covers the included language examples and a local C header include.

## What's next?

The immediate goal is to make the language and compiler reliable. Later, I'd like H to have more complete C interoperability and additional compilation targets. For now, the C backend keeps the compiler small and lets me focus on the language itself.

H started as an attempt to make C a little nicer to write. It grew into a language and compiler of its own. I'm seeing how far I can take it.

## Changelog

See [CHANGELOG.md](CHANGELOG.md) for what changed in each release.

## Licence

H is licensed under the GNU General Public License, version 3. See [LICENSE](LICENSE).
