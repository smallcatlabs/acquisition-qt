# The constexpr-mutex definition's fixture

A CMake project with no languages and no targets. The `mutex_definition`
tests (`tests/CMakeLists.txt`) configure it, each in a directory of its own
under the build tree, to hold `cmake/mutex_definition.cmake`: the module that
makes `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` a definition of every directory
of the real build, fails the configure when one lacks it, and can be included
from the top-level directory only (F78 in `docs/cleanup/findings.md`).

`dependency` stands for a fetched dependency, a project of its own, and
`dependency/inner` for a directory of that dependency's own. `CASE` chooses
what is configured:

| `CASE` | What the fixture does | The configure |
|---|---|---|
| `after` | includes the module, then adds `dependency` | succeeds, and the fixture finds its expected definition, alone, in all three directories |
| `before` | adds `dependency`, then includes the module | fails, naming `dependency` |
| `root` | includes the module, then empties its own directory's definitions | fails, naming the fixture's directory |
| `inner` | includes the module first; `dependency/inner` empties its definitions | fails, naming `dependency/inner` |
| `child` | does not include the module; `dependency` does | fails, naming `dependency` and, as where the module must be included, the fixture's directory |
| `function` | includes the module inside a function, then adds `dependency` | succeeds, as `after` does |

The fixture's `CMakeLists.txt` writes the expected definition out for itself.
It is the one place outside the module that says what the definition is, so a
change to the macro's name or to its condition in the module fails the
`after` and `function` cases until the fixture is changed with it. Change
both only when the definition is meant to change.

`cmake/mutex_definition_test.cmake` runs one case and checks how it ends: a
case that must fail passes only if the configure fails, names that directory
(for `child`, both directories) and cites F78.
