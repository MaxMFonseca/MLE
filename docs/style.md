# Code style

This is for changes to the engine itself. In your own game, use any style you like.

`.clang-format` and `.clang-tidy` take care of layout and common mistakes. This page covers the rest.

## Names

- Types are `CamelCase`, functions `camelBack`, variables `snake_case`. Constants, macros and enum values are `UPPER_CASE`.
- Private members end in `_`.
- Variables that hold an `Expected` end in `_r`. Check them right away:

~~~cpp
const auto text_r = readFileString(path);
if (!text_r.has_value()) {
    MLE_W("Could not read {}: {}", path, text_r.error());
    return text_r.error();
}
~~~

- A name with `Hnd` owns something, like `ImageHnd` (a `std::unique_ptr`). A name with `Ref` is a plain pointer that may be null, like `ImageRef`. Don't use `shared_ptr` for these.
- Creation parameters go in a struct called `CI`: `Image::CI{.extent = size}`.

## Types

- Use the short names: `u8 i32 u64 f32 usize`, `vec2f vec3f mat4f`, `Bytes`, `Path`.
- Literal suffixes are upper case: `1.0F`, `2U`.
- **This one is personal.** C++-style casts are ugly. I wish I could write `(x as T)`, but I can't, so it's `as<T>(x)` for `static_cast` and `rAs<T>(x)` for `reinterpret_cast`. There is no `dynamic_cast`, because we build with `-fno-rtti`.

## Errors

- No exceptions. Anything that can fail outside of our control (files, scripts, drivers, settings) returns a `Result` or an `Expected`.
- Error messages say what went wrong, where, and how to fix it.
- `MLE_CHECK` catches bugs in the calling code. It is always on and ends the program with a crash report.
- `MLE_ASSERT` does the same for slower checks. It is off in `release`.
- A mistake in a file or script must never end the program.

## Classes

- Order: public types, public functions, private functions, private data. Each gets its own label.
- If a class can't be copied or moved, `MLE_NO_COPY_MOVE(Class)` comes first.
- `X::i()` is only for services: one per program, started and stopped by `Engine`.
- If a function can be called from any other thread than the main one, say so in the header.

## Files and comments

- One class per pair of files, named after the class. Helpers for one file go in `namespace {`.
- Use `///` for what a caller needs to know. Comments inside the code explain why, not what.
- Always use braces with `if`. Return early instead of nesting.

## Tests

- `Unit` is for logic, `Gpu` for graphics code, `Engine` for everything that needs the whole engine, and `Stress` for damaged files, many threads and timing.
- Each test checks one rule that matters. Don't test getters, defaults or other people's libraries.
- Tests never wait for a fixed time and never depend on each other.
