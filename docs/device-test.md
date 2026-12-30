# Test on an MPC

Do this with the zip GitHub built, on an empty project, before every release. Tick what you saw, not what you expect.

**First use**
- [ ] The plugin is listed as steMPC and goes on a drum track as an insert effect; the track sounds the same with it on
- [ ] SPLIT sends you to the MODELS tab; the download shows progress and finishes; Cancel and restarting it carry on
- [ ] Before the second MPC restart the screen asks for one; afterwards that line is gone

**Models**
- [ ] All, Instruments, Vocals and Cleanup each show the right models from the top of the list; the figures at the top are right
- [ ] A model that is no longer offered but is on the MPC is in the list, and can be used and removed
- [ ] A drag scrolls, a flick runs on, a tap opens the model's page, and BACK returns to the same place in the list
- [ ] Get a second model from its row: percent shows there, and it doesn't take over. Select switches, and SPLIT offers its stems
- [ ] REMOVE asks first; KEEP keeps; removing frees the room shown, and the model in use falls back to another

**Splitting**
- [ ] The list follows the pool: add a sample in MPC, load another project. It scrolls, the picked sample is highlighted
- [ ] 6 stems: they are **in the sample pool** and the list, with the right names, and they play
- [ ] Pick a sample that is only in a saved project, one from Samples, and one from an expansion (asks to save the project first)
- [ ] AUDITION on: a tap picks and plays, a second tap stops; off: a tap only picks. It stays as it was after a restart
- [ ] Stems from a split before the restart go in with ADD TO POOL after it
- [ ] Only the stems that are switched on are made; the last one can't be switched off
- [ ] Stems show their picture in the list; other samples show none
- [ ] A song with vocals and guitar
- [ ] Press SPLIT while the sequence plays: playback stops
- [ ] Cancel half way: nothing is left behind
- [ ] The progress and time left look right

- [ ] Split a stem: its stems are one level further in, with an arrow of their own, and SPLIT is off for them
- [ ] Download to: goes through the drives; a model on a drive splits, and isn't listed as installed with the drive out
- [ ] Stems are under their sample; the arrow folds them; both lists sort by their headers, and stay so after a restart

**Merging**
- [ ] MERGE: stems get a box, samples are dimmed, and after the first pick so are other samples' stems
- [ ] Merge two stems: the new one is in the pool under the same sample, and plays
- [ ] MERGE again without merging: back to splitting, with the same model and stems as before

**Removing**
- [ ] REMOVE: every row gets a box. Remove a stem and a sample: both leave the pool, and their files are still there
- [ ] Record something and try to remove it: "Only in this project"
- [ ] Split again: the removed stem comes back without a new split

**Gen1**
- [ ] MODELS shows both sizes; a download goes through its steps, and only the converted model is left
- [ ] Cancel while it converts, then Resume: it converts without downloading again

**Living with MPC**
- [ ] Save the project with the plugin in it, load it again
- [ ] Remove the plugin during a split: MPC stays fine
- [ ] A one-minute sample: note the time and temperature
- [ ] Install over an existing version: the models and the one in use are kept
- [ ] Uninstall in the Plugin Manager after a restart, without opening steMPC: the plugin, its models (also on a drive) and its folder in `MPC Documents/Devices` are gone, the stems are still there

Then add the version to `tested.json`.
