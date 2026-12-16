# Contributing

Thanks for your interest in improving panobeauty.

## Development workflow

1. Fork the repository and create a topic branch from `main`.
2. Configure with warnings-as-errors and tests enabled:

   ```bash
   cmake --preset dev-debug
   cmake --build --preset dev-debug
   ctest --preset dev-debug
   ```

   On Windows with a multi-config generator you can also use:
   `cmake -S . -B build -DPANOBEAUTY_WARNINGS_AS_ERRORS=ON`, then
   `cmake --build build --config Debug` and `ctest --test-dir build -C Debug --output-on-failure`.

3. Add unit tests for behavioural changes under `tests/`. Tests must be deterministic,
   platform independent and must not require network access.
4. Run `clang-format -i` on touched C++ files (the repository ships a `.clang-format`).
5. Keep public headers self-contained and C++17 compliant. Avoid compiler-specific extensions;
   the CI matrix builds with MSVC, AppleClang and GCC under `-Wall -Wextra -Wpedantic -Werror`.

## Commit messages

Use short imperative subjects, e.g. `pano: handle zero direction in equirect mapping`.
Reference issues in the body where relevant.

## Pull requests

- Keep changes focused; unrelated refactors belong in separate PRs.
- Describe the motivation, the approach and any behaviour changes to public APIs.
- CI (Windows/macOS/Linux Debug+Release, ASan+UBSan, install-consumer) must be green.