# How a version gets to the cars

**Merging a higher version into `main` releases it.** Nothing else does, so ordinary changes can be merged at any time.

```sh
python tools/core.py bump homebrew 1.6.2             # to every car
python tools/core.py bump carplay-full 0.7.0-testing   # only to cars on the testing channel
```

`bump` raises both numbers in `app.conf` and takes the next version letters from [`letters.txt`](../letters.txt). Commit both files and open a pull request.
After the merge GitHub tests everything that belongs to the app, whatever changed, and then releases the files that were built in that very run.

## Two channels

| Version | goes to | |
|---|---|---|
| `1.2.0` | everybody | also to the testing channel, so that nobody stays behind on it |
| `1.2.0-testing` | the testing channel | any other ending works too, such as `-beta`; Homebrew's own has to be `-testing` |

A car gets onto the testing channel in Homebrew: for Homebrew itself **Updates from** in the settings; for the other apps, switch on the repository
`<organisation>/sensus-core@testing`. To make a tested version final, bump it to the number without the ending.

## What a release holds

* `core-<number>`, the latest release: the newest final version of **every** app, also of those that did not change, so its page is all that somebody needs.
* `core-<number>-testing`, a pre-release: the apps that are new on the testing channel.
* `beta-testing`: only the indexes of that channel, always at the same address. Homebrew knows channels by their tag. **Never delete or rename it.**

`spappstore.json` is what Homebrew reads for its own updates, `apps.json` lists the other apps. That list is also on the branches `feed` and `testing`, where cars read it:
the store is `<organisation>/sensus-core@feed` in Homebrew. Never delete these branches. Both files name each package by its address, size and SHA-256.
Older versions stay on the list, so do not delete old releases: cars go back to them.

Each app has a VBF for each part number in `components.toml`. Homebrew also has `_update.vbf`, for a car whose Homebrew is running, and `Homebrew_rescue.vbf`.

## The version letters

A car's own installer refuses a VBF whose letters are not higher than the last it was given, whichever app that was. So all apps here share one row, `letters.txt`,
which only grows. Do not hand out a VBF with letters that are not in it. If two pull requests both took the same letters, the second one to merge shows a conflict there:
undo its bump, update the branch and bump again.

## To take a release back

A car never goes to a lower number by itself. Undo the change, bump to a **higher** version and merge that. In the meantime, making the previous `core-<number>` the latest
release on GitHub keeps the bad one from being offered to more cars.

## If a release run fails

Run its failed jobs again: what is there is completed. The index is written last, so until then cars are offered nothing new.
