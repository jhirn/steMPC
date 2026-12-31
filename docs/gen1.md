# Gen1

**TL;DR:** steMPC runs on Gen1 MPCs since 0.3.0. It gives the same stems as on Gen2, but takes about six times as long: 3 min 15 s for a 15-second sample with 6 stems on an
MPC One+. That's the only Gen1 MPC it has been tested on.

This exists because of [@anthonytheinventor](https://github.com/anthonytheinventor), who wrote the engine for it from scratch, converted and
checked the models, and tested it all on their One+ ([pull request](https://github.com/jhirn/steMPC/pull/1)).

## Before you install

- **Which MPCs.** Gen1 is the One, One+, Live, Live II, X, Key and Force. They all have the same kind of processor, so it should run on each of them, but only the One+
  has been tried. If you have another one, [tell us how it goes](https://github.com/jhirn/steMPC/issues). You need MPC OS 3.11.
- **It's slow.** Count on about 13 seconds for each second of audio with BS-RoFormer SW. That makes a 4-second loop about a minute, and a 1-minute sample about 13 minutes.
  Short samples are the way to go. ViperX 1053 takes a little longer, and BS Vocals probably about three times as long.
- **Playback stops** during a split, and the MPC is busy with it until it's done. You can cancel.
- **A download needs more free space than the model takes in the end.** The MPC converts each model to a smaller version once, after the download, and for a while both are there:

| Model | Download | Converted | Free space needed |
|---|---|---|---|
| BS-RoFormer Vocals | 102 MB | 53 MB | 208 MB |
| BS-RoFormer SW | 350 MB | 179 MB | 582 MB |
| The largest, like Denoise | 457 MB | 233 MB | 743 MB |

- **Converting takes a while too**, about a minute and a half for the largest models. If you cancel then, **Resume** goes on from the finished download. That last part was
  added after the tests on the One+, so it has only been tested on a computer.
- **The models have "8-bit" in their name**, and so do their stems. A Gen2 MPC keeps its own full models, also on a card that you move between the two.
- **The stems differ slightly from the ones on Gen2**, because of the smaller models. The difference is at least 27 dB below the mix, and much lower for most models.

## Install

Take `steMPC-<version>-mpc-armv7.zip` from the [latest release](https://github.com/jhirn/steMPC/releases/latest). The `aarch64` zip is for Gen2 and doesn't run on Gen1. The
rest is in the [README](../README.md#install), and everything about using it is in the [manual](manual.md).

# The engine

The 32-bit MPCs have an engine of their own, `engine/gen1/`. `engine/gen1/build.sh` builds it, `mise run release:gen1` packages it.

- **Speed.** 193 s in the plugin for a 15-second sample with 6 stems on an MPC One+, from SPLIT to the stems in the pool: 12.8 s for each second of audio. The engine
  started by hand takes 154 s, or 38.5 s for a 4-second chunk. Saving and adding the stems is about 5 s of the difference; the rest hasn't been looked into.
  The [plain build](#against-the-plain-build) took 245 s for a chunk.
  Mel-Band Kim takes 33.6 s for a 4-second chunk, against 211 s with the plain build. Karaoke by Gabox has the same shape but hears 8 seconds at a time,
  closer to the 11 it was made for: 72 s for a chunk, and 145 s for a 15-second sample against 134 s in 4-second chunks (engine started by hand).
  ViperX 1053 takes 224 s in the plugin for a 15-second sample. The rest haven't been timed. Going by their number of operations, a 4-second
  chunk should take 25 to 60 s, and about 115 s with BS Vocals.
- **Memory.** 90 MB at most with BS-RoFormer SW, 140 MB with Mel-Band Kim and 225 MB with Karaoke by Gabox; the others need 85 to 190 MB (measured on a PC). It stays the same however long the sample is: the engine reads and writes the audio as it goes.
- **Models.** All the models that are offered on Gen2. After a download the service has the engine turn it into 8-bit weights, about half the size (350 MB
  becomes 180 MB, 457 MB becomes 233 MB). Checking and converting a 457 MB download takes about 1 min 30 s on an MPC One+; `service/gen1.go` has the list. They are models of their own, such as "Mel-Band Kim 8-bit", with their own files and stem names. Both versions are on the drive until the conversion is done, so
  a 457 MB download needs 743 MB free. Gen2 MPCs keep the full models, also when they share a card.
- **Sound.** On one 15-second clip, against the same arithmetic in full precision, the difference is 27 dB or more below the mix in bass and other, 34 or more in guitar,
  40 or more in drums and vocals. With Mel-Band Kim it is 41 dB below the mix, with Karaoke by Gabox 40.
  The other models, on a PC: BS-RoFormer Vocals 39 dB, BS Vocals 46, Male-Female 35, ViperX 1053 37, De-Reverb 45, De-Reverb-Echo V2 47, Denoise 51, and Crowd 43 with
  applause made for the test. In full precision, the difference from the engine that Gen2 uses is 53 dB or more below the mix with every one of them.
- **Another model.** `model.h` is the network, and `stems.cpp` includes it once for each kind of model (BS or Mel-Band) and token width. The number of layers and stems and the
  time step come from the file. A model of a kind and width that is there needs no new code, only an entry in `service/gen1.go` and a check of how its stems sound in 8 bits.
- **How.** The weights and attention are 8-bit integers multiplied by hand-ordered NEON assembly for the Cortex-A17, everything else is 32-bit float. Each of the
  four threads is pinned to a core of its own: the One+ keeps cores 2 and 3 free, so threads that don't ask never run there.
- **Safety.** It stops when the processor reaches 90 °C (it was 55 °C after a split) or less than 200 MB of memory is free.
- **Checks.** `engine/gen1/build.sh test` builds a self-check of the kernels, which runs under `qemu-arm` or on an MPC.

## Against the plain build

The engine that Gen2 uses, built for 32-bit as described at the end of this page (commit 60c2d72, 16-bit model, four pinned threads), started by hand like
this one, on the same MPC One+ and the same 4 seconds of a song, all 6 stems:

| | Plain build | `engine/gen1/` | |
|---|---|---|---|
| Time | 245 s | 38.5 s | 6.4 times as fast |
| For each second of audio | 61 s | 9.6 s | |
| Peak memory | 630 MB | 89 MB | 7 times less |
| Processor | 55 °C | 55 °C | |

- The plain build ran once, `engine/gen1/` several times, with the MPC app open. At that rate a 15-second sample would take the plain build about 16 minutes; that wasn't run.
- The stems differ by 40 dB or more below the mix. For that comparison the stems of `engine/gen1/` were made on a PC.

The rest of this page was written before that, for anyone who wanted to try. Its times are from an MPC Live III.

# What we knew before

## TL;DR

- The engine builds for Gen1 unchanged and gives practically the same stems under emulation. [Measured since](#against-the-plain-build): 245 s for a chunk.
- The code that made it fast on Gen2 can't run on Gen1's processor. The matrix math needs a new version for it.
- An 8-bit model saves about 150 MB of memory with almost no change to the stems. Shorter chunks save memory too, but sound worse.
- The GPU was slower than the CPU on Gen2, and Gen1's has no Vulkan driver.

## What we did, and what worked

A 4-second chunk of audio went from 21.0 s to 13.4 s, and a 15-second sample took 54 s. These are the numbers for 0.1.1. Later versions are
faster, with what [how it works](how-it-works.md) describes under *Engine*.

- **Pinning one thread to each fast core.** Without it, two threads sometimes shared a core and everything waited for them. Using all eight cores was far
  slower (185 s for a chunk), because the fast ones wait for the slow ones.
- **Our own matrix multiplication** in 16-bit float NEON, with data packed to fit the cache. Attention runs through it too: 1.8 to 3.9 times faster.
- **A NEON version of GELU**, which ggml ran one number at a time: 3 times faster.
- **4-second chunks with a 0.33 s crossfade.** The usual 50% overlap took 134 s for the 15-second sample. No overlap left clicks at the joins.

It isn't fully streamed: the engine keeps the whole input and every finished stem in memory until the end. Peak is about 750 MB for 15 seconds, 1 GB for a
minute.

## What didn't work: the GPU

- Mesa's open-source Vulkan driver (PanVK) runs on the Live III's Mali-G610, so no driver had to be written.
- ggml's matrix shader ran out of registers and crashed the job by using up the driver's memory. A small shader of our own fixed that.
- In 16-bit float the results were wrong. We never found out why.
- In 32-bit float they were right, but slower than the CPU: 198 ms against 52 for a feed-forward step, 348 against 181 for attention. Only GELU was faster.
- We stopped there, without timing a full chunk.

Gen1's Mali-T760 has no Vulkan driver in Mesa at all, only OpenGL ES 3.1 and OpenCL ([table](https://docs.mesa3d.org/drivers/panfrost.html)).

## What changes on Gen1

- **None of our fast code applies.** It needs 16-bit float math and 32 vector registers. The Cortex-A17 has neither: 16 registers, 32-bit float only.
- **About 2 GB of memory**, shared with MPC.
- **The engine and the service build for it unchanged.** Under emulation on a Mac, one second of audio gave practically the same stems as the 64-bit build. That says
  nothing about speed.
- **Expect minutes, not seconds.** The 6-stem model needs about 1,290 billion operations per chunk. If each core does one 4-wide multiply-add per cycle
  (not confirmed), a 15-second sample can't take less than about 1.5 minutes, and real code will be well above that.

## Saving memory

The 6-stem model on one 15-second instrumental clip, 64-bit build on a Mac. The last columns say how far below the stem the difference from the model's own settings
(13.4-second chunks, 50% overlap) is: higher is closer.

| Model | Chunk | Peak memory | Bass | Drums | Other |
|---|---|---|---|---|---|
| 16-bit | 4 s (what we use) | 756 MB | 27 dB | 24 dB | 17 dB |
| 8-bit | 4 s | 610 MB | 27 dB | 24 dB | 17 dB |
| 16-bit | 2 s | 595 MB | 23 dB | 20 dB | 11 dB |
| 8-bit | 2 s | 442 MB | 23 dB | 20 dB | 11 dB |
| 16-bit | 1 s | 501 MB | 15 dB | 12 dB | 12 dB |

So try an 8-bit model first: it saves about 150 MB and changes almost nothing. Shorter chunks save memory too, but the stems get worse, and they don't save time.

## What we haven't tried

Roughly in the order we would:

1. Timing the plain build on a real Gen1 MPC. One number would tell us a lot. ([Done since](#against-the-plain-build).)
2. ggml's `llamafile/sgemm.cpp` assumes 32 registers on any ARM chip with NEON. Gen1 has 16. It's a one-line change.
3. NEON softmax and GELU for 32-bit. ggml only has them for 64-bit, so Gen1 does them one number at a time.
4. A matrix kernel in NEON or assembly for the A17, in 32-bit float. 12×4 fits its 16 registers. This is where most of the time goes.
5. Packing the model's weights once at load, not on every call.
6. Writing stems to disk as chunks finish, to save memory.
7. Timing 8-bit models on an MPC with pinned threads. `tools/models/quantize_q8.py` makes them; our fast code and the plugin only take 16-bit ones.
8. A smaller model. The ones we tried all take about as long, whatever their file size. Asking for fewer stems doesn't help either.
9. On Gen2: the NPU, or sharing work between CPU and GPU.

## For your coding agent

```yaml
task: make the separation engine run well on armv7 (RK3288, 4x Cortex-A17 1.8 GHz, NEON, VFPv4, 16 Q registers, no fp16 arithmetic, no dotprod, ~2 GB)
status: builds unmodified; stems match the 64-bit build under QEMU; 245 s and 630 MB per 4 s chunk on an MPC One+
files:
  engine/gen2/build.sh: fetches pinned BSRoformer.cpp and ggml into build/, applies its patches/, cross-compiles with zig
  engine/gen2/patches/ggml.patch: bsr_fast.h (pack, kern 24x8, gemm, attn, gelu_erf), hooks, BSR_PIN, BSR_THREADS, Vulkan experiment
  engine/gen2/patches/bsroformer.patch: BSR_XFADE crossfade
  build/engine/src/inference.cpp: ProcessOverlapAddPipelined (chunks, overlap-add, buffers to stream)
  build/engine/src/model.cpp: graph and tensor shapes
  service/job.go: runEngine (command, BSR_PIN), separate (memory check)
  service/gguf.go: rejects models that aren't 16-bit
  tools/bench/opbench.cpp: times and checks single operations; tools/bench/compare_stems.py: compares stems
build_gen1:
  - run engine/gen2/build.sh once, then repeat its cmake steps in a new folder
  - zig target: arm-linux-gnueabihf.2.31   # engine/gen2/toolchain/cc and c++
  - CMAKE_SYSTEM_PROCESSOR: armv7l         # engine/gen2/toolchain/mpc.cmake
  - flags: -mcpu=cortex_a17 -O3
  - service: CGO_ENABLED=0 GOOS=linux GOARCH=arm GOARM=7 go build
run: >
  BSR_FORCE_CPU=1 BSR_THREADS=4 BSR_PIN=0,1,2,3 BSR_XFADE=14336
  ./bs_roformer-cli model.gguf in.wav out.wav --chunk-size 176400 --overlap 1   # input: 44.1 kHz stereo
armv7_today:
  bsr_fast.h: compiled out (needs __ARM_FEATURE_FP16_VECTOR_ARITHMETIC)
  mul_mat F16xF32: llamafile tinyBLAS<4> in F32; VECTOR_REGISTERS is wrongly 32
  soft_max, gelu_erf: scalar expf and erff
cost_per_4s_chunk: 1290 GFLOP; 83% mul_mat with constant weights, 17% attention
shapes: {frames: 345, bands: 62, dim: 256, ff: 1024, heads: 8, dim_head: 64, layers: 12}
armv7_notes:
  - VFMA has no by-element form; VMLA does (Dm in d0-d15)
  - no vdivq_f32, vaddvq_f32 or vfmaq_laneq_f32
rules:
  - keep Gen2 unchanged; guard new code with defined(__ARM_NEON) && !defined(__aarch64__)
  - engine changes go in engine/gen2/patches/; build/ is generated
  - check results first, then speed; never trust emulated timings
  - later, for the plugin: job.go pins to cores 4-7, plugin/vst.json only targets aarch64
```
