# Automatic builds and releases

Homebrew is released together with the other apps of this repository: see [docs/releasing.md](../../../docs/releasing.md) at the top.
What is special about it:

* It takes its updates from the latest release of the repository that built it. CI writes that address into `update-repo.txt` in the package. A build made with
  `python tools/core.py build homebrew` on a PC has none, and never looks for updates.
* A version that ends in `-testing` takes its updates from the testing channel, and has a violet icon that says BETA (`assets/beta`). The gear, **Updates from**, changes the channel.
* `python build.py release` is not used here: `tools/core.py` makes the index.
