# Code style

`.clang-format` and `.clang-tidy` know the layout and the usual mistakes. This is the rest.

## Names

- Types are `CamelCase`, functions `camelBack`, variables `snake_case`, constants, macros and enum values `UPPER_CASE`.
- Private members end in `_`. A variable with an `Expected` ends in `_r` and is tested at once:

~~~cpp
const auto text_r = readFileString(path);
if (!text_r.has_value()) {
    MLE_W("Could not read {}: {}", path, text_r.error());
    return text_r.error();
}
~~~

- `ImageHnd` owns an `Image` (`std::unique_ptr`), `ImageRef` only looks at it (a pointer that may be null). No `shared_ptr`.
- What a class needs at the start is its struct `CI`: `Image::CI{.extent = size}`.

## Types

- The short ones: `u8 i32 u64 f32 usize`, `vec2f vec3f mat4f`, `Bytes`, `Path`. Suffixes are upper case: `1.0F`, `2U`.
- **This is personal.** C++ style casts are ugly. I wish I could use `(x as T)` but I can't, so it is `as<T>(x)` for `static_cast` and
  `rAs<T>(x)` for `reinterpret_cast`. There is no `dynamic_cast`, we use `-fno-rtti`.

## Errors

- No exceptions. What can go wrong outside of the program (files, scripts, drivers, settings) returns a `Result` or an `Expected`,
  with a message that says what, where, and what would be right.
- `MLE_CHECK` is for mistakes in the code that calls. It is on in every build and ends the program with a crash report.
  `MLE_ASSERT` is the same for checks that cost time, and only on in `debug`, `dev` and the sanitizers.
- An error in a file or in Lua never ends the program.

## Classes

- `public:` types, `public:` functions, `private:` functions, `private:` data, each with its own label.
- `MLE_NO_COPY_MOVE(Class)` comes first when a class is neither copied nor moved.
- `X::i()` is only for real services: one per program, started and stopped by `Engine` in a fixed order.
- A header says which threads may call what, unless it is only the main thread.

## Files and comments

- One class per pair of files, and the files have its name. Helpers of one file are in `namespace {`.
- `///` for what a caller has to know, in one line if possible. Comments in the code say why, not what.
- Braces around every `if`, and an early return instead of another level.

## Tests

- `Unit` for everything that needs no window, `Engine` for the rest.
- A test is about one rule that somebody would miss. No tests of getters, defaults or other people's libraries.
- A test never waits for a fixed time and never depends on another one.
