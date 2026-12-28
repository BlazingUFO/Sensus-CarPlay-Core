# Sensus core

Community software for Volvo SPA head units (Sensus), built and tested in the open.

| | |
|---|---|
| [Homebrew](apps/homebrew) | the app installer: finds, installs and updates apps on the centre display |
| [Android Auto+](apps/android-auto) | Android Auto on the full screen, by cable or Wi-Fi, with a map on the driver display |
| [CarPlay Full](apps/carplay-full) | CarPlay on the full screen |
| [CarPlay Core](libs/carplay-core) | what CarPlay Full is built on, with a [small example app](libs/carplay-core/example) to start your own from |

The apps are one store in Homebrew, `<organisation>/sensus-core@feed`. Everything else is in a second one, the **community repository**, `<organisation>/sensus-community@feed`: anybody can add an app there. Its apps are built from source by GitHub too,
but nobody here reviews their code. Homebrew has that repository in its list, switched off until you switch it on.

> [!CAUTION]
> **Installing unofficial software can permanently damage your car's head unit.** No warranty: you use it at your own risk. Apps have full access to the unit.
> This project is not affiliated with Volvo, Apple or Google, and no Volvo files are in here or will be provided.

## Install

Take `Homebrew_v….vbf` from the latest release and follow [these steps](apps/homebrew/README.md#install). The other apps are then in Homebrew's list.
What each app needs, and on which IHU versions it has run in a car, is in its own README.

## Take part

[CONTRIBUTING.md](CONTRIBUTING.md) has all of it. In short:

```sh
pip install -r requirements.txt           # Python 3.11 or later; CI uses 3.12
python tools/core.py check                # the rules
python tools/core.py build carplay-full   # dist/carplay-full: a zip for Homebrew, and VBFs for a USB stick
python tools/core.py suites               # the tests there are
python tools/core.py test carplay-core
```

* [How a version gets to the cars](docs/releasing.md)
* [Setting up the organisation on GitHub](docs/github-setup.md)

## Licences

Each part keeps its own: Android Auto+ [GPL 3.0](apps/android-auto/LICENSE), CarPlay Full and CarPlay Core [GPL 2.0](libs/carplay-core/LICENSE),
Homebrew [PolyForm Noncommercial](apps/homebrew/LICENSE.md), which does not allow selling it. The build tools in the `ihu` folders and `tools/` are from Homebrew and under
its licence. The whole history of each project is in this repository's.
