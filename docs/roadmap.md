# Roadmap

**TL;DR:** Two things are next. One is pulling a single instrument out of a sample, such as a sax or a violin. It sounded good on a Mac and
should run on the engine steMPC already has. The other is splitting a drum track into kick, snare, toms, hi-hat and cymbals, which sounded
good enough to try but needs a second engine. Neither is perfect: results are
mixed and depend on the sample. Neither has run on an MPC yet, and nothing here has a date.

## Single instruments

**Status:** tried on a Mac, not started on the MPC.

MVSep Mega 53 is a set of BS-RoFormer models that each pull out one instrument. There's one for most things you'd sample: saxophone, trumpet,
violin, organ, electric guitar, congas and so on. We tried some on 20-second excerpts of public domain recordings:

- Saxophone, trumpet and trombone from a big band, violin from a Bach concerto, and electric guitar and violin from a country song all gave
  usable stems.
- Harpsichord came out nearly silent on the Bach recording. There may not be one in it, so that one is untested.
- The drum models in the set are weaker. See *Drum splitting* below.

Expect mixed results. A model can miss its instrument, or let others through that sound like it, and how well it does depends on the sample.

### What MVSep can target

Some of these overlap, like strings and violin.

| Group | Targets |
|---|---|
| Vocals | vocals, lead vocal, backing vocal |
| Guitars and plucked | guitar, acoustic guitar, electric guitar, banjo, mandolin, ukulele, dobro, sitar, harp |
| Bass | bass, double bass |
| Keys | keys, piano, digital piano, organ, synth, harpsichord, accordion |
| Strings | strings, bowed strings, violin, viola, cello |
| Brass | brass, trumpet, trombone, French horn, tuba |
| Winds | wind, woodwind, saxophone, flute, clarinet, oboe, bassoon, harmonica |
| Drums and percussion | drums, kick, snare, toms, hi-hat, percussion, congas, tambourine, triangle, timpani, bells, glockenspiel, marimba, wind chimes |

### What it takes

1. **Conversion.** Each model is a 78 MB PyTorch file and has to become a GGUF file. The layers have the same names as in models we already
   convert, so it should go through the converter we have. The MPC would do it after the download, so we don't host anyone's models.
2. **Sharing the common part.** About 53 MB was identical in the files we compared. Keeping it once leaves about 25 MB per instrument.
3. **A time on the MPC.** The models are of a similar size to the ones we run, so a similar time is likely. It hasn't been measured.
4. **Choosing instruments.** One entry under Instruments in MODELS with a list to tick, instead of an entry for each. SPLIT then offers the ones
   you have.
5. **Several from one sample.** Each instrument is its own run, so three take three times as long. The instruments overlap, so each run works
   on what the last one left, and the parts add up to the sample.
6. **The license.** The code the models come from is MIT. We haven't found a license for the models themselves, so MODELS has to say so.

Stem names already say which model made them, so these would sit beside the stems you have.

## Drum splitting

**Status:** tried on a Mac, not started on the MPC.

The model is jarredou's DrumSep from 2025, an MDX23C model that makes all five stems in one pass. We compared it with the older six-stem
DrumSep by aufr33 and jarredou, and with MVSep's single-drum models, on two 4-second loops:

- Kick and snare come out well, about the same with both DrumSeps.
- Hi-hat is usable. On a jazz loop with a ride pattern, most of the ride ended up in the hi-hat stem and the cymbals stem was nearly empty.
- Neither loop had clear toms, so toms are still untested.
- MVSep's drum models left the hi-hat almost silent and their toms partly repeated the kick.

Expect mixed results here too: parts of the kit bleed into each other, and similar sounds can land in the wrong stem. Two loops isn't much, so
more drum tracks come first.

### What DrumSep can target

Kick, snare, toms, hi-hat and cymbals. Ride and crash share the cymbals stem.

### What it takes

1. **A second engine.** The engine in steMPC runs BS-RoFormer models, and MDX23C is a different design built mostly from convolutions.
   [stems.cpp](https://github.com/betweentwomidnights/stems.cpp) runs the older DrumSep in C++ on ggml, the library our engine uses, and is
   MIT licensed. The 2025 model has the same layer sizes but five outputs and longer windows, so it should run there too. That's untested.
2. **A time on the MPC.** From the number of operations, a 4-second loop could take 20 to 30 seconds or more before any tuning. That is an
   estimate. If the real number is much worse, this stops here.
3. **Speed work.** The hand-written code that made our current engine fast is for a different kind of math, so most of it won't carry
   over. Convolutions need their own.
4. **Memory.** The model was trained on 12-second windows. Shorter ones need less memory, and 3 and 6 seconds ran fine on a Mac. How they
   sound against 12 hasn't been compared.
5. **Conversion.** The model is a 438 MB PyTorch file and has to become a GGUF file, at about half the size in 16-bit.
6. **The plugin.** MODELS needs to know which engine a model uses, and SPLIT needs buttons for the drum stems.
   MODELS would get a Drums button.
7. **The license.** We haven't found one stated for this model. That has to be settled, or shown clearly in MODELS, before it's offered.

## Groups

**Status:** not started. Merging, which it needs, is there.

Choose on the SPLIT page which stems belong together, and get each group as one stem: drums and bass in one, the rest in another. Each group
would have its own color. The model still makes all its stems, so a split takes the same time. Until then you can split first and then
[merge](manual.md#merging-stems).

## Splitting a stem further

A stem can be split once more, and its parts go one level below it in the pool list. That's as deep as it goes for now. To go further, you
could move a stem to the top level and give it a name of its own. It would then be a sample like any other, with two levels
below it again.

## More choice in the number of stems

A 4-stem option (vocals, drums, bass and other) next to 2 and 6, from a model with a clear license if we can find one.

## Stems on their own track

Put finished stems on a new track with pads already assigned, so they can be played right away.

## Other models

HTDemucs and SCNet are possible too, alone or blended with what we have. Each needs a second engine, and a blend adds up the time of its models, so
only if listening tests make a case for it.
