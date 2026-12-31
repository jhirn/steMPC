# Releasing

Releases are built in GitHub Actions, never on a laptop, and attested: a signed statement that this repository's workflow, at
this commit, built these exact files.

The repository has to be public: the catalog needs it, and GitHub only attests builds of private repositories on Enterprise plans.

## Every release

1. Set `VERSION` and the version at the top of `README.md`, there also in the note's link to the released README (it works once the tag is there), and date the version's section in `CHANGELOG.md`. Take Open MPC's current tools: put the newest `main` commit of
   [open-mpc/mpc-vst-plugins](https://github.com/open-mpc/mpc-vst-plugins) in `tools/openmpc.sh`.
2. `mise run ci`, commit, push.
3. **Dry run:** `gh workflow run release.yml`. It builds the zips for Gen2 and Gen1 and keeps them with the run; it publishes and attests nothing.
4. Test the zip for your MPC ([device-test.md](device-test.md)) and add it to `tested.json`.
5. Tag it: `git tag v<VERSION> && git push origin v<VERSION>`. The workflow builds, attests and makes a **draft** release.
6. Download the draft's zips, check each with `gh attestation verify <zip> --repo jhirn/steMPC`, install yours, then publish the draft.

## Open MPC's catalog and the Plugin Manager

Once the first release is public, open a pull request on open-mpc/mpc-vst-plugins that adds
[tools/release/catalog-entry.json](../tools/release/catalog-entry.json) as `catalog/plugins/stempc.json`. Later releases appear by themselves. Its `screenshot` is
pinned to a release's tag; move it when the screens change.

The automatic check lists "network", "runs programs" and "loads code at runtime". What to tell the reviewer:

- **Network:** the service downloads models from huggingface.co, only when the user presses the button: from a fixed list with pinned revisions and
  SHA-256. Models are data, not programs.
  The plugin itself only uses a local socket.
- **Runs programs:** the plugin starts the service, and the service starts the engine.
- **Loads code at runtime:** part of ggml, the engine's library, for loading GPU backends. We build it with the CPU only and don't use it.
