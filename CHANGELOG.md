# Changelog

All notable changes to steMPC. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and
versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html). The version lives in `VERSION`.

## [Unreleased]

### Added

- MERGE: pick two or more stems of a sample and get them back as one, like everything except the drums. The originals stay.
- Gen1 (32-bit) MPCs, in a zip of their own (`-mpc-armv7.zip`): the same models in smaller 8-bit versions,
  on a new engine written for their processor. A 15-second sample takes about 3 min 15 s with 6 stems on an MPC One+.
  By [anthonytheinventor](https://github.com/anthonytheinventor). MODELS shows the size of the download and of the converted model, and how much free space it needs.
- The model list shows a bar while a model downloads, and the bar also moves while the download is checked and, on Gen1, converted.

### Changed

- The stems are saved one at a time, so a long sample needs less memory at the end.
- A split says before it starts when there isn't enough space for its working files.
- When a download can't start or fails, the model list says why. It only said "Try again".
- The message about too little space for a download gives the right number, and how much is free.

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
