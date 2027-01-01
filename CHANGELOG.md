# Changelog

All notable changes to H and its compiler, HCl, are listed here.


## Latest Release

## [0.1.2] - 2027-01-01

### Added

- String concatenation with `+` and `+=`.
- String comparison with `==`, `!=`, `<`, `<=`, `>` and `>=` (byte-by-byte dictionary order).
- `string.length`, in bytes.
- Automatic cleanup of strings built by local variables and parameters.
- Global strings initialized with expressions.
- `/* */` block comments.
- Tests for strings, compiler fixes and name clashes.

### Changed

- `input()` returns a new string on every call instead of reusing one buffer.
- Names declared in H (except `main`) get an `hu_` prefix in the generated C. C code in your own headers can no longer refer to them by their plain names.
- Variables declared without a value start as zero.
- Division by a constant zero, a variable used in its own initializer, a struct containing itself and very deeply nested expressions are now compile errors.

### Fixed

- Inferred variables such as `x = "a"` produced C that did not compile.
- Plain and self-referencing structs needed `typedef`.
- Names clashing with C keywords, library functions or compiler helpers broke the build or silently called the wrong function.
- Comment lines inside blocks and Windows line endings caused parse errors.
- `range()` near the integer limits could loop forever.
- Unset string fields could print `(null)`.

## [0.1.1] - 2026-12-25

### Changed

- Symbol lookup uses a hash table, making large programs compile much faster.
- HCl is built with `-O3`, link-time optimisation and stripping.
- Comments removed from the source and examples.

## [0.1.0] - 2026-12-23

### Added

- First release of H and HCl: indentation-based syntax, static types, a C backend and example programs.

[Unreleased]: https://github.com/Hewlett26/h/compare/v0.1.2...HEAD
[0.1.2]: https://github.com/Hewlett26/h/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/Hewlett26/h/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/Hewlett26/h/releases/tag/v0.1.0
