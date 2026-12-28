# Contributing

Is it a new app? It most likely belongs in `sensus-community`. In here are Homebrew, Android Auto and CarPlay, and what they are built from.

## A pull request

1. Make your change. Keep it to one thing.
2. `python tools/core.py check`, and the tests of what you touched: `python tools/core.py suites` lists them. Those that need Windows say so.
3. Open the pull request, and say what you tried in a car and on which IHU version. "Not in a car" is a fine answer; a wrong one is not.

GitHub then builds all apps, runs the tests of what you changed, and looks whether two apps get in each other's way. One check counts in the end: **ok**.
At the bottom of the run's page are the built files, to try in a car: put the VBF on a USB stick and use Homebrew's **Install from USB**. The car's own update
refuses version letters that it has had already, so the VBF of a pull request may not go in that way.

**Do not raise the version** unless the change should go out to cars: merging one that does releases it. [How that works](docs/releasing.md).

## The rules, which `check` looks at

* No programs, packages or firmware in the repository. Never anything of Volvo's.
* An app's `PackageID` never changes. No two apps share one, nor a `PartNumber`, a name or a program's name.
* `Version` and `VersionName` go up together, and never down. `letters.txt` only grows.
* Actions in workflows are fixed to a commit.
* A test has to find a real fault. Do not make a failing one pass by weakening it; say so if you think that it is wrong.

## To add something

* **A test:** put it in the app's `tests/`. If the suite lists its parts (`PARTS`, `STORIES`), adding it there is all. Else add it to the suite in `components.toml`.
* **An app or a library:** a folder in `apps/` or `libs/`, and an entry in `components.toml`. No workflow has to change.

## Where the parts come from

They were separate projects, and their history is in here. A change made in one of the old repositories can still be taken over:

```sh
git fetch https://github.com/aaayd/SPAppstore main
git merge -X subtree=apps/homebrew FETCH_HEAD       # the same with apps/android-auto, libs/carplay-core and apps/carplay-full
```

Look at the result before you push it: what was changed or taken out here on purpose (versions, workflows) can come back as a conflict.
