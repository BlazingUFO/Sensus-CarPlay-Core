# Setting up the organisation on GitHub

Nothing in the workflows names the organisation: they take it from where they run. The two repositories have to be called `sensus-core` and `sensus-community`, or see
*Other names* below.

## Once

1. Make the organisation, and two empty **public** repositories in it. (Public: Homebrew cannot log in, and Actions minutes are free.) Under the organisation's
   *Settings, Authentication security*, require two-factor authentication: whoever can merge here can reach people's cars.
2. Push `main` of both. Each push runs all tests and **releases nothing** yet.
3. In both, *Settings, Actions, General*:
   * *Workflow permissions*: **read** repository contents. The release jobs ask for more by themselves.
   * *Approval for running fork pull request workflows*: **require approval for first-time contributors**.
4. In both, *Settings, Rules, Rulesets, New ruleset, Import a ruleset*: take [`.github/ruleset-main.json`](../.github/ruleset-main.json). It lets nobody push to `main`
   directly or rewrite it, and wants the check **ok**. The core also wants one approving review; in the community repository's file it is none.
5. In both, *Settings, Environments, New environment*: `release`, limited to the branch `main`. In the core, add **required reviewers**: then each release waits for a click by one of them.
6. In both, leave *Settings, General, Releases, Immutable releases* **off**: the `beta-testing` release is rewritten.

## The first release

Until the variable is set, everything runs except publishing. When you are content with a run of `main`:

1. In the core: *Settings, Secrets and variables, Actions, Variables*: `RELEASES` = `on`. Then *Actions, Main*, the last run, **Re-run all jobs**.
2. Install that `Homebrew_v….vbf` in **one** car and use it for a while. Its default repositories and its updates are now the organisation's.
3. The same variable in the community repository, then *Actions, Main, Run workflow*.

## Cars that have Homebrew already

They look for updates at `aaayd/SPAppstore`, and will until a version from there says otherwise. An update can carry a new address (`update-repo.txt`), so one release there that
names `https://github.com/<organisation>/sensus-core/releases/latest/download/spappstore.json` moves them all. That is for that repository's owner to decide and do.
Until then the two must not both count on from the same version. Apps that were installed from `aaayd/SPAppstore-Repo` keep getting updates from there until somebody moves them in Homebrew
(the small button at the app).

## Other names

| Variable | in | |
|---|---|---|
| `COMMUNITY_REPO` | the core | `owner/name` of the community repository, which Homebrew starts with |
| `CORE_REPO` | the community | `owner/name` of the core, whose tools it uses |

Do not rename the core later: cars read their updates from its address.
