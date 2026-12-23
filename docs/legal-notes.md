# Legal, brand & compliance notes (practical guardrails)

> **Not legal advice.** This is an engineering checklist so the product and repository stay on the safe side of the
> line. Have a lawyer review before a paid/public launch. Primary sources: the
> [Minecraft EULA](https://www.minecraft.net/en-us/eula), the
> [Minecraft Usage Guidelines](https://www.minecraft.net/en-us/usage-guidelines) and the
> [Minecraft Brand Guidelines](https://www.minecraft.net/en-us/brand-guidelines) — read the current versions before
> release; they change.

## What Voxel is (and isn't)

- **An unofficial, third-party desktop tool** — a render studio that reads Minecraft: Java Edition world saves the
  user selects and produces images with a real-time GPU renderer. It is **not a game, not a clone, not a modded
  client or server, not a launcher**. It has no gameplay, does not connect to Mojang/Microsoft services, does not
  touch accounts, DRM or authentication.
- **Original code**: everything in the repo (Blood packages, the C23 D3D12 shim, HLSL/GLSL-free shaders, presets,
  icon, docs) is written for this project. No Minecraft/decompiled code, no copied mod code, no third-party shader
  code is used. Format knowledge (Anvil/NBT, blockstate/model JSON) comes from public documentation and the
  community's long-standing interoperable tools.
- **Precedent**: this is the same category as Chunky, Mineways, jmc2obj, Amulet Editor, MCA Selector, Blockbench —
  third-party tools that read worlds and/or assets from the user's own installation.

## Assets and data — the rules the code follows

| Rule | Where it lives |
|---|---|
| **No Mojang assets in the repo or the app**: no client jars, textures, models, sounds, fonts, language files, worlds. `.gitignore` excludes `testdata/worlds/`, `testdata/assets/`, `testdata/packs/` and `.minecraft` copies; the CardyCraft test world lives outside the repo; committed test fixtures are tiny original/synthetic files | `.gitignore`, `docs/PLAN.md` §2.4/§11 |
| **Assets are read at runtime from the user's own computer**: the `.minecraft` client jar they already own, or a jar / zip / resource pack / folder they choose. Nothing is downloaded or scraped from Mojang/Microsoft servers, and no game files are bundled in the installer | `mcdata` pack sources |
| **Worlds are read-only.** Voxel never writes into a world folder; caches/bakes go to the app's own `%LOCALAPPDATA%\Voxel\cache` | `anvil`, settings |
| **No accounts, no telemetry.** No Microsoft/Mojang login, no analytics, no network calls by default | app settings |
| **Third-party packs, LUTs, shaders are user-supplied, never bundled.** Their own licenses apply (some packs forbid commercial use) — the pack manager shows the source; we ship none | pack manager |
| **Built-in presets, filters and effects are ours.** "Shaderpack-inspired" looks are original parameter sets with generic names — no third-party shader code, textures, or names ("SEUS-like", "BSL-like", …) in the app or marketing | `scene`, `docs/art-direction.md` |
| **Fonts**: Geist is SIL OFL; any other bundled font must be license-compatible (record it in `THIRD-PARTY-NOTICES`) | app assets |
| **Exports**: images are rendered from the user's own assets. If the stretch "export world slice to glTF/OBJ" ever ships, export geometry only (or reference the user's own textures) — do not turn it into a Mojang-asset extractor/repackager | stretch list |

## Renders and screenshots the user makes

- Output images are generated from assets on the user's machine. Mojang's Usage Guidelines contemplate sharing and
  monetizing videos/screenshots/art made in or from Minecraft (e.g. renders, thumbnails, portfolio pieces), which is
  what this tool is for. What the guidelines do **not** allow is selling Minecraft itself, its assets, or merchandise
  using Minecraft branding — so the docs say: your renders are yours to use; you're responsible for how you use them.

## Naming and brand use

- **Product name `Voxel`** — no "Minecraft", "Mojang", "Microsoft" or their marks in the product name, exe name,
  icon, domain or social handles.
- **Descriptive references only**: e.g. "Voxel — a render studio for Minecraft: Java Edition worlds", "Open a
  Minecraft world", "Minecraft Java Edition 1.18+". This is nominative use; UI copy uses it descriptively, not as a
  brand.
- **Never use** the Minecraft logo, Creeper face, block-art logos, Mojang/Microsoft logos or official key art in the
  icon, UI, store listing or marketing. Our icon (viewfinder brackets + amber cube) is original.
- **Required disclaimer** (About box, README, installer, store page):
  *"Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft."*
- **No implied endorsement** — don't say "official", "partnered", "approved"; don't use Mojang trademarks in ads or
  paid keywords.
- **Don't name presets/looks after shaderpacks, mods or creators** without permission — use generic descriptors
  (`Neon Night`, `Golden Aerial`, `Warm Cinematic`…). Credit builders only for worlds/screenshots you have permission
  to show.

## Support & community boundaries

- No bypassing of Minecraft authentication, licensing, or online services; Voxel works fully offline.
- No distributing worlds downloaded from servers/realms or other people's packs — the app opens what the user
  points it at.
- Render region / clip region features operate on the user's local save; they are not a server-map ripper.

## Release checklist (before public distribution or selling)

- [ ] README + About box carry the unofficial-product disclaimer; product name/icon/store text contain no Mojang
      marks (search the repo: `Minecraft`, `Mojang`, `Microsoft` in names, logos, metadata).
- [ ] Audit the repo and installer payload: no jars, asset dumps, third-party packs/LUTs/shaders, or worlds
      (`git ls-files | Select-String -Pattern '\.jar$|assets/|level.dat'` → only synthetic fixtures).
- [ ] `THIRD-PARTY-NOTICES` up to date (Geist OFL, any other bundled dependency); app license chosen.
- [ ] Screenshots in store/marketing made from your own worlds (or with builder permission), following the Usage
      Guidelines; no Minecraft logo in the listing.
- [ ] Review current EULA / Usage Guidelines / Brand Guidelines; legal review before paid release.
