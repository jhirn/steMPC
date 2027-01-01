# steMPC manual

## TL;DR

- steMPC lists the samples in the project you have open. It isn't a file browser. If the list is empty, see [Where are my samples?](#where-are-my-samples)
- Pick a sample from the pool, choose stems, press SPLIT. The stems go into the pool and into `Samples/steMPC`.
- Turning stems off doesn't make a split faster. A shorter sample does.
- To put stems back together, tap MERGE under the pool. To take samples out of the project, tap REMOVE.
- WAV files up to 6 minutes. Playback stops during a split.
- On a Gen1 MPC a split takes longer, and a download needs more free space than the model takes in the end. See [Gen1](#gen1).
- If stems don't show up in the pool, restart the MPC and press ADD TO POOL.

## Where are my samples?

The list is MPC's sample pool: every sample in the project you have open, and nothing else. steMPC can't browse your drives. To split a file from a drive or
an expansion, load it into the project first with MPC's own Browser, onto a pad for example. Something you just sampled is there already. The list updates by itself.

If it's empty, look at the message in it:

| It says | What to do |
|---|---|
| No samples in this project yet | The project has no samples yet. Load or record one |
| Restart MPC to see your samples | steMPC isn't connected to the pool. Check that **Unverified Controller Scripts** is on in **Preferences > Enhancements**, then turn the MPC off and on. This is needed once after installing |
| Turn on Unverified Controller Scripts, or Turn on Enhancements | That setting is off. Turn it on in **Preferences > Enhancements**, then turn the MPC off and on |
| Reading the sample pool | Wait a few seconds |
| A part of steMPC is missing | The install isn't complete. Install it again with the Plugin Manager |
| MPC won't run steMPC from this drive | MPC OS doesn't run programs from some drives. Install steMPC on the internal drive |
| steMPC didn't start | Turn the MPC off and on. If that doesn't help, install steMPC again |

If the list still doesn't match the project after that, [send a report](#send-a-report) with the message you see.

## Stems

- Stems are named after the sample and the model: "Night Drive Drums (BS-RoFormer SW)". A number is added only when a different sample has the same name.
- Splitting a sample again with the same model uses the stems you already have. If you turned on one more stem, only that one is saved. To make
  them all anew, delete the sample's folder in `Samples/steMPC`.
- They are 24-bit, 44.1 kHz WAV files. Copies stay in `Samples/steMPC` on the drive the sample is on. The original is never changed.
- Silent stems are left out, and the screen says which.
- Every split takes the same time, however many stems are on.
- Stems are listed under their sample by name. If you rename a stem in MPC it moves to the top level, and if you rename the sample, all its stems do. Give them their old names
  and they go back.
- AUDITION plays the first minute of a sample, through the track steMPC is on. Tap again to stop.

## Merging stems

MERGE, under the pool, puts stems back together. For a loop without its drums, split it, tap MERGE, tick everything but the drums and press the big MERGE button.

- Only stems of the same sample can go together, up to 6 at a time. Samples at the top level can't be picked. What can't be picked is dimmed.
- The ones you picked show on the right. Tap one there, or its row, to take it out again.
- The new stem is named after what's in it, "Night Drive Bass + Other (BS-RoFormer SW)", or "(Merged)" when the stems come from different models. The stems you merged stay in the pool.
- If the sum would clip, it's turned down just enough to fit.
- Tap MERGE under the pool again to go back to splitting.

## Removing samples

REMOVE, under the pool, takes samples and stems out of the project. Tap it, tick what should go, press the big REMOVE button and then YES.

- Files on your drives are never deleted. You can load a sample again with MPC's Browser, and SPLIT brings stems back from `Samples/steMPC` without splitting again.
- A sample that is only in this project can't be picked, since it would be lost. That's something you recorded and didn't save as a sample. Saving the project isn't enough,
  because MPC may drop its copy the next time you save.
- steMPC finds a file by its name and length. If you changed how a sample sounds but not how long it is, save it under another name first.
- Pads that use a sample you remove go silent. steMPC doesn't check for that.
- Playback stops when you remove something.

## Models

<p align="center"><img src="screenshots/models.png" width="760" alt="The MODELS screen: each model with its size, stems, license, and a Get, Select or Selected button"></p>

The **MODELS** tab lists the models with their size, number of stems and license. At the top it says which one is selected and how many
you have. The one in use says **Selected** in green. Tap **Get** to download a model and **Select**
to split with it. Tap anywhere else on its row to see what it does, who made it and where it comes from, and to remove it.

| Model | Group | Gives | Good for | Size | License |
|---|---|---|---|---|---|
| BS-RoFormer SW | Instruments | bass, drums, other, vocals, guitar, piano | Drums, bass, vocals, guitar, piano, other | 350 MB | none stated |
| ViperX 1053, by ViperX | Instruments | melody, rhythm | Drums and bass together, apart from the rest | 197 MB | none stated |
| BS-RoFormer Vocals, by anvuew | Vocals | vocals, music | Vocals and music, the smallest download | 102 MB | GPL-3.0 |
| Mel-Band Kim, by Kimberley Jensen | Vocals | vocals, music | Best published vocal score | 457 MB | MIT |
| BS Vocals, by Gabox | Vocals | vocals, music | Best published score for the music without vocals | 320 MB | none stated |
| Karaoke by Gabox | Vocals | lead, backing | Lead vocal apart from the backing vocals | 457 MB | none stated |
| Male-Female by aufr33 | Vocals | male, female | Splits a duet into its two voices | 264 MB | none stated |
| De-Reverb, by anvuew | Cleanup | dry, reverb | Takes reverb off | 181 MB | GPL-3.0 |
| De-Reverb-Echo V2, by Sucial | Cleanup | dry, echo | Takes reverb and echo off | 228 MB | non-commercial |
| Denoise, by aufr33 | Cleanup | clean, noise | Takes noise off | 457 MB | none stated |
| Crowd, by aufr33 & ViperX | Cleanup | crowd, music | Takes the audience off live recordings | 457 MB | none stated |

Tap a column's header to sort by it, and again to reverse it. The buttons under the list show all the models,
or only the ones for **Instruments**, **Vocals** or **Cleanup**. A line under each name says what it's good for. Where that mentions a score, it's the
one published with [python-audio-separator](https://github.com/nomadkaraoke/python-audio-separator), compared with the other models that have one.

**Download to**, at the top, says where new models go. Tap it to go through the internal storage and each drive that's attached. **Space used** is what
your models take there, and **Space free** is what's left on it. On a drive they are
in a folder called `steMPC Models`. Changing it doesn't move the models you have. steMPC looks on every attached drive, and a model's page says where it is. If you unplug
a drive, its models can't be used until it's back.

Earlier versions offered more vocal models that did nearly the same job. If you downloaded one of those, it stays in your list and keeps working until
you remove it.

A download shows how far it is, then "Checking the download". Without enough free space it doesn't start, and says how much is needed and how much is free.

The list is part of steMPC, so it shows without internet too. Models you've downloaded keep working offline, and also when they're taken off Hugging Face. Only **Get** needs it. It's a good idea to [keep a copy](own-models.md#keep-a-copy-of-your-models) of the ones you care about.

On Gen2 you can also add models that aren't in the list: [Add your own models](own-models.md). They have to be RoFormer models for now. Support for more engines is coming soon.

steMPC's engine reads RoFormer models in the GGUF format. The 4-stem models I found on Hugging Face, and those for more than 6 instruments, are only
there as PyTorch files, which it can't read.

> [!IMPORTANT]
> The models are made by others and downloaded from Hugging Face, not from this project. Some are for non-commercial use only, and many state no
> license at all. Check that before you release music made with one.

## Gen1

steMPC works the same on a Gen1 MPC, but takes longer, and a download needs more free space than the model takes in the end. The Size column in MODELS shows both sizes, as
"457/233 MB", until you have the model, and its page says how much free space it needs. Read [Gen1](gen1.md) before you install.

## Limits

- WAV files up to 6 minutes, at any sample rate.
- One minute of audio took a little under 2 minutes with the 6-stem model on a Live III.
- Playback stops when a split starts.
- A stem can be split again, and its stems go under it in the list. Those can't be split any further.

## If something goes wrong

| The screen says | Do this |
|---|---|
| Restart MPC once | Check **Unverified Controller Scripts** (step 1 of [Install](../README.md#install)), then restart the MPC |
| N stems saved, not in the pool yet | The split worked. Press ADD TO POOL, after a restart if it asks for one |
| No file found for a sample | Save the project in MPC, then pick it again. steMPC finds a sample by its name, or a new recording by its length, and doesn't search the big `Expansions` libraries |
| This project has unsaved edits | A sample of that length was reversed, normalized or changed in another way in Sample Edit. Save the project in MPC, then pick it again, so steMPC doesn't split the old version |
| Only in this project | Save the sample from MPC's sample editor first, then pick it again |
| Stop playback first | Stop the sequence and press TRY AGAIN |
| Not enough free memory | Close other plugins or use a shorter sample |
| N MB needed, N MB free | Make room, or choose another drive with **Download to** |
| Download failed | Check the network and tap **Try again** or **Resume**; it carries on where it stopped |

### Send a report

The **?** at the bottom right of **MODELS** lists the things to check first. If that doesn't help, steMPC can save what I need to find out what's
wrong:

1. Plug a USB drive or SD card into the MPC.
2. Open steMPC, go to **MODELS**, tap the **?** and press **SAVE REPORT**. This works even when steMPC itself doesn't start.
3. When it says "Report saved", tap **View report** under it if you want to read it first. Then plug the drive into your
   computer. The file is called `steMPC report.txt` and isn't in a folder.
4. Open a [new issue](https://github.com/jhirn/steMPC/issues/new), write what you did and what happened, and drag the file into the text box. You need a free
   GitHub account for that. If you don't have one, send me the file wherever we're already talking.

It has your MPC model and MPC OS version, steMPC's version and files, the file names of your models, the free space on your drives, memory and temperature, the
three Enhancements settings steMPC needs, and steMPC's logs.

It doesn't have audio, passwords, network details or any other settings. The names of your drives, samples and projects are taken out. If you added
[your own models](own-models.md), their file names are in it. It's a plain text file. Nothing is sent by itself.

## Uninstall

Remove steMPC in the Plugin Manager. The downloaded models and the controller script go with it. Your stems stay, in `Samples/steMPC`. So do
[models you added yourself](own-models.md) to a drive, but not the ones you put on the internal drive.

Models on a drive that isn't plugged in at that moment can't be removed. Delete the `steMPC Models` folder on it yourself. An update keeps
your models and settings.

## What's next

The models and features being looked at are in the [roadmap](roadmap.md).
