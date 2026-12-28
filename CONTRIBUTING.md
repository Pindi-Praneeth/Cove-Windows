# Contributing to Cove

Cove welcomes contributors to its Windows x64 preview. Make small, reviewable changes that solve a documented problem.

## Good first contributions

- Reproduce a native-window, rendering, focus, accessibility or data-handling bug with a small harmless fixture.
- Add a regression test that would fail before the fix. Improve test determinism, resource use or diagnostics with measured evidence.
- Refine an existing feature without duplicating its UI, adding polling or expanding its scope.
- Correct documentation against the current build; identify inaccurate wording, capability limitations or privacy claims.

Please check existing issues and pull requests before beginning. For a proposal that changes behavior, ask for maintainer feedback before doing a large implementation. Avoid drive-by refactors or new dependencies without a clear user benefit.

## Development and checks

Use an x64 Visual Studio 2022 developer environment with C++ desktop tools and a recent Windows SDK. Follow the commands in [README.md](README.md#build-from-source) and project conventions in [AGENTS.md](AGENTS.md).

1. Work in a branch from the intended, verified source commit.
2. Make one coherent change at a time. Keep the existing architecture, user preferences and fallback behaviors unless the issue requires changing them.
3. Run the matching portable logic tests and native tests. Native HWND interaction and the compile/test/package workflow must pass before a new candidate is delivered.
4. Include real Windows acceptance steps for issues that synthetic CI cannot fully reproduce. Keep UI snapshots synthetic or sanitized.
5. For performance changes, state the exact before/after revision, device or runner, fixture, comparison method, and what you did not measure. Avoid generalized claims from one hosted run.

## Bug report template

- Cove version / exact build commit:
- Windows build, CPU/GPU or hardware details only if relevant:
- Monitor, DPI/scale, pin/hover mode and motion settings:
- Steps to reproduce with safe sample data:
- Expected behavior:
- Actual behavior:
- Reproducibility and whether restart changes the result:
- Sanitized screenshot or brief log excerpt, when useful:
- Relevant test result / prior build that worked:

Do not put secrets, personal clipboard history, full local paths, private file names, calendar entries, credentials, unredacted crash dumps or settings backups in an issue. If reporting a vulnerability or sensitive data exposure, use [SECURITY.md](SECURITY.md) instead.

## Pull request checklist

- [ ] Linked approved issue or clearly defined user-facing problem.
- [ ] Minimal, reviewable diff with no unrelated architecture churn.
- [ ] Test that exercises the failure case or clear evidence explaining the manual gate.
- [ ] Exact verification steps and actual results; no fabricated benchmark figures.
- [ ] Considered privacy, file safety, accessibility and compatibility with saved preferences.
- [ ] Preserved prior license and attribution notices. New content has a compatible license.

A pull request passing CI is not the same as a release. Do not merge, sign or publish releases unless authorized by the project maintainer. If you use AI assistance, follow the repository's contribution rules, review the work yourself and be prepared to explain and reproduce it. Do not assume generated output is correct or licensed.

## Licensing

Cove is distributed under [GNU GPL v3](LICENSE) and is derived from [Astraeus 2.10.0 by Icetist](https://github.com/Icetist/Astraeus/tree/8c7e6aa2ffa5bd036a3b835eaeec311054f0b518). Preserve upstream copyright, license and third-party notices; identify modifications. Submit only work you have rights to contribute under the project's license. See [README credits](README.md#credits-and-license).
