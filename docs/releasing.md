# Release builds

## Local builds

See [BUILDING.md](../BUILDING.md) for the Windows and Linux presets, tests, and
offline Boost setup.

## GitHub releases

Run the **Release** workflow manually from the Actions tab to build and test
the selected ref on Ubuntu and Windows. A manual run uploads the downloadable
artifacts to that workflow run.

To publish a version, push its tag after the intended commit is on GitHub.

```sh
git tag v0.9
git push origin refs/tags/v0.9
```

GitHub publishes the release after both platform builds and their tests pass.
The release includes x64 Linux and Windows executables, the offline source
archive, and SHA-256 checksums. Create a draft for the same tag first to supply
custom release notes. Tags with a suffix such as `-rc.1` publish as prereleases.
