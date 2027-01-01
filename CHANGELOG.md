# Changelog

All notable changes to steMPC. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and
versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html). The version lives in `VERSION`.

## [Unreleased]

## [0.3.1] - 2026-12-31

### Added

- You can add your own models on Gen2: copy a file to the MPC and it shows up in MODELS. [How to do it](https://github.com/jhirn/steMPC/blob/v0.3.1/docs/own-models.md).
- steMPC tells you when a setting it needs is off in Preferences > Enhancements, and when its install isn't complete.
- The list in MODELS says which drive each installed model is on.
- The **?** in MODELS lists what to check, and can save a text file with what's needed to find a problem. [What's in it](https://github.com/jhirn/steMPC/blob/v0.3.1/docs/manual.md#send-a-report).

### Fixed

- MODELS goes back to the list when you've used SPLIT in between, instead of staying on a model's page.
- A new recording can be split without saving the project first.
- Samples you edited in MPC are split the way they are now. When steMPC can't tell, it asks you to save the project first.
- When a model in the list is gone from Hugging Face, **Get** says so. Models you've already downloaded keep working.

## [0.3.0] - 2026-12-29

**steMPC now runs on Gen1 MPCs, and that's thanks to @anthonytheinventor.** They wrote a new engine from scratch for the older processor, over 6 times as fast there as the one Gen2 uses, got every model we offer running on it in a fraction of the memory, and tested it on their own MPC One+. All of it came as [one pull request](https://github.com/jhirn/steMPC/pull/1). Thank you!

If you have a Gen1 MPC (One, One+, Live, Live II, X, Key or Force), **[read this first](https://github.com/jhirn/steMPC/blob/v0.3.0/docs/gen1.md)**:

- It's a lot slower than Gen2. A 15-second sample takes about 3 min 15 s with 6 stems.
- It has only been tested on a One+.
- A download needs more free space than the model takes in the end, up to 743 MB.
- Take the zip that ends in `armv7`. The one that ends in `aarch64` is for Gen2.

Also new: you can merge stems, and clear samples you don't need out of the pool.

### Added

- Gen1 support, by @anthonytheinventor. The models are converted on the MPC to a version about half the size, and MODELS shows both sizes and how much free space a download needs.
- [MERGE](https://github.com/jhirn/steMPC/blob/v0.3.0/docs/manual.md#merging-stems): pick two or more stems of a sample and get them back as one, like everything except the drums. The originals stay.
- [REMOVE](https://github.com/jhirn/steMPC/blob/v0.3.0/docs/manual.md#removing-samples): pick samples and stems to take out of the project's pool. Files on your drives are never deleted, and a sample that has no file outside the project can't be picked.
- The model list shows a bar while a model downloads, and the bar also moves while the download is checked and, on Gen1, converted. (@anthonytheinventor)

### Changed

- The stems are saved one at a time, so a long sample needs less memory at the end. (@anthonytheinventor)
- A split says before it starts when there isn't enough space for its working files. (@anthonytheinventor)
- When a download can't start or fails, the model list says why. It only said "Try again".
- The message about too little space for a download gives the right number, and how much is free.
- An empty sample list says in the middle of the screen what to do.
- The manual explains [what the sample list shows](https://github.com/jhirn/steMPC/blob/v0.3.0/docs/manual.md#where-are-my-samples), and what to do when it's empty.

## [0.2.0] - 2026-12-28

Splitting is almost twice as fast. On a Live III the stems of a 15-second sample are ready in 31 seconds, down from about 55, and they
sound the same.

Choosing a model is easier too. MODELS is now a short list sorted into Instruments, Vocals and Cleanup, with a button for each. Every model in it has
its own job, and a line under its name says what it's good for. Models you already downloaded stay in your list.

### Added

- You can choose where models are downloaded. **Download to** at the top of MODELS goes through the internal storage and every drive that's attached. Models are found on all of them, and a model's page says where it is.
- Splitting a stem puts its own stems one level below it in the list. Stems at that second level can't be split again.

### Changed

- A sample isn't split twice with the same model. Stems you already have are added to the pool from their files, and only missing ones are made.
- A stem's name says which model made it, like `Night Drive Drums (BS-RoFormer SW)`. Stems from different models sit side by side.
- Uninstalling removes the downloaded models and the controller script too. Updates keep the models. Your stems always stay.
- The SPLIT page shows the name of the model in use, and only as many stem buttons as that model has.
- After a split the button stays off until you pick another sample, model or choice of stems.
- Each kind of stem has its own picture.
- The main buttons are in Akai's red.

### Fixed

- The arrow that folds a sample reacts across its whole width.
- Folding a sample away deselects a stem under it, so AUDITION no longer plays one you can't see.

## [0.1.1] - 2026-12-27

### Changed

- The manufacturer is now jhirn, so the plugin's folder is `jhirn - VST - steMPC`. The installer moves your models
  over. If you copied 0.1.0 by hand, move its `models` folder into the new one, then delete
  `Pragmatic Idealist - VST - steMPC`.
- The license is at the top level of the zip and of the plugin folder, as `LICENSE`.

## [0.1.0] - 2026-12-27

The first release. Tested on an MPC Live III with MPC OS 3.11 (build 20261129170449).

### Added

- An insert effect with two tabs: SPLIT (pick, preview, split, cancel) and MODELS.
- Works on the project's sample pool: pick a sample, get its stems back there. AUDITION plays them as you pick.
- Percent done and time left, measured during the split.
- Each stem can be switched on or off. Stems are listed under the sample they came
  from, and can be folded away.
- A list of models to choose from, each with its size, stems, license and web page. Get, select and remove
  them, and see the disk space they take.
- Both lists sort by a tap on a column's header.
- Finished stems are added to the project's sample pool, and saved in `Samples/steMPC`.
- ADD TO POOL for stems made before MPC was restarted.

### Known limits

- Gen2 only. WAV files up to 6 minutes. Playback stops while a split runs.
