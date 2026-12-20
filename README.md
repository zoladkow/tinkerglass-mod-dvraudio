# Template (`template`)

A minimal standalone [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod to use as a starting point for your own mods.

It demonstrates:
- reading a setting from `config/<id>.conf` (`watch_opens`),
- interposing a libc function (`open`) safely inside `dji_glasses`,
- adding a menu entry with a C callback via `core.menu`,
- publishing live status to the goggles' Home screen and mod page (`home`, `page`, `tg_status_store`).

## Starting a new mod

1. Create your own GitHub repository from this template (**Use this template** → **Create a new repository**). Naming it `tinkerglass-mod-<name>` is a convention; the mod ID comes from `mod.json`.
2. Update [`mod.json`](mod.json) and [`template.c`](template.c):
   - Set `"id"` (2–32 lowercase characters `[a-z0-9_]`; use `<owner>_<name>` for third-party mods to avoid ID collisions) and update `TG_MOD("<id>")` in `template.c` to match.
   - Update `"name"`, `"version"` (e.g. `"0.1.0"`), `"summary"`, `"description"`, `"authors"`, `"capabilities"`, `"maturity"` (`"alpha"`, `"beta"`, or `"stable"`), and `"links"`.
   - Set `"platforms"` to the DJI platform IDs and SemVer firmware ranges your mod supports (without leading zeros, e.g. `"zv902": "1.0.1600"` for `01.00.1600`).
   - Add `"images"` (relative screenshot paths) or `"web": { "panel": "web/Panel.svelte" }` if your mod ships screenshots or a custom web panel.
   - Replace or update `LICENSE`, `NOTICE`, and `THIRD-PARTY-NOTICES` for your own project and dependencies.

## Developing and testing locally

Clone the [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) platform repository (requires Node ≥ 24, pnpm, and Android NDK r25+) and place your mod checkout under `mods-external/`:

```sh
git clone https://github.com/tinkerglass-org/tinkerglass
git clone https://github.com/<owner>/<your-mod-repo> tinkerglass/mods-external/<your_id>
cd tinkerglass && pnpm install
```

External checkouts in `mods-external/` are picked up automatically regardless of `maturity`:

```sh
./tg dev build                     # compile platform + local mods in mods-external/
./tg dev push <your_id>            # RAM install on the goggles (gone after a reboot)
./tg logs -f --mod <your_id>       # follow your mod's logs
./tg web                           # local web app with live rebuilds of mods-external/
```

To build a standalone marketplace release archive (`out/tinkerglass-mod.zip`) locally:

```sh
./tg dev pack --dir=mods-external/<your_id>
# if your mod has a web panel:
./tg dev panel --dir=mods-external/<your_id>
./tg dev pack --dir=mods-external/<your_id> --panel="$PWD/out/panels/<your_id>"
```

## Publishing to the marketplace

1. **Add the repository topic:** in your GitHub repository's **About** settings, add the topic `tinkerglass-mod`. The mod proxy and CLI reject repositories without it.
2. **Keep [`.github/workflows/ci.yml`](.github/workflows/ci.yml):** it runs tinkerglass's reusable `mod-build.yaml` on pushes/PRs and `mod-release.yml` on `v*` tags (pinned to a `tinkerglass-org/tinkerglass` commit SHA).
3. **Tag a release:** set `"version"` in `mod.json` to a plain SemVer version (no prerelease suffix), commit, and push a matching `v<version>` tag:

   ```sh
   git tag v0.1.0
   git push origin main v0.1.0
   ```

   CI validates `mod.json`, builds `tinkerglass-mod.zip` (including any `web.panel`), attaches a GitHub Actions build-provenance attestation, publishes the GitHub release, and announces it to `https://api.tinkerglass.org`.

### Trust and visibility

By default, the tinkerglass web app and CLI only list and install mods built in `tinkerglass-org` or attested by tinkerglass maintainers.

- Anyone can test or install third-party mods immediately by enabling **Developer mode → Show and install untrusted mods** in the web app (or passing `--allow-untrusted` to `./tg mod`).
- Maintainers can vouch for a third-party release with `./tg mod attest <repository-url>`, which makes that release trusted in the default catalog.
- Mods can also be added to the [`tinkerglass-org`](https://github.com/tinkerglass-org) GitHub organization on request so their releases are trusted by default.

## Further reading

- [Writing a mod (`docs/mods.md`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/mods.md) — `mod.json` schema, rules for code inside `dji_glasses`, web panels, contracts, and the hub
- [Home and status files (`docs/mods.md#home`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/mods.md#home) — cards, pills, footer, and logs
- [Local mod development (`docs/dev.md#local-mod-checkouts`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/dev.md#local-mod-checkouts) — toolchain setup, live web panels, and testing
