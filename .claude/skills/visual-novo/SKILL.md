---
name: visual-novo
description: Rules for changing how Mira looks and works, also away from Windows. Use for every change of a screen, theme, logo, bar or rice, and for every bug fix in this repository.
---

# Working on Mira

The code rules of `CONTRIBUTING.md` apply here too.

## Looks

1. **The app wears the rice.** No screen writes a color: all come from `Theme` (`ui/theme.slint`), filled by `themeOf()` (`apps/settings/model`). Only the logo (black and white) and samples have fixed ones.
2. **Use the parts of `ui/common.slint`**, not those of `std-widgets`: Slint's own follow Windows, not the rice.
3. **Flat color, gradients, round corners and pictures only.** No blur, no shadow: the CPU draws the window, and that keeps it light.
4. **No text that explains the obvious.** One sentence for a setting, and only when it avoids a mistake.
5. **Nothing disappears.** Before changing a page, list what it reads and calls in `Api`; check after with `tools/preview/coverage.py`.
6. **Contrast:** 4.5:1 for text, 3:1 for controls. `themeOf()` sees to it, and a test checks it.
7. **Keyboard and Narrator:** every control takes focus, shows it, answers Space and Enter, and has a name.
8. **New text** is written in English inside `@tr()`, with its translation in `apps/settings/lang/pt_BR.tsv` in the same commit. `scripts/translations.ps1` says what is missing and writes the `.po`.
9. **Logo:** the name alone, in leaning marker letters; the icon is its M. `apps/resources/icon.py` draws them all.

## Logic

1. A bug is a bug once its path is written: input, state, wrong result, line.
2. A fix comes with a test that fails before and passes after. If only Windows can prove it, say so.
3. The person's Windows comes first: nothing changes without a way back (the `IModule` contract).
4. `libs/domain` knows nothing of Windows. What can be a pure function goes there, or to `model`, and is tested.

## Before calling it done

| Check | How |
|---|---|
| It compiles | the Slint compiler without warnings, and C++ for Windows |
| It looks right | draw each screen at 1280x800, 820x520 and 200%, and look at it |
| Nothing is gone | `coverage.py` |
| The logic holds | unit tests |
| It runs | open the real window, change pages, close it |
| Other eyes | someone who did not write it reads the diff |

Say apart what was **seen working**, what was **only compiled**, and what **only Windows can prove**.

## Away from Windows

- Tools, builds and test pictures stay outside the repository, in one folder, deleted at the end.
- No push, release or change to someone's PC without the owner asking.
