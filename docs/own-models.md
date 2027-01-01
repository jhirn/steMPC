# Add your own models

Copy a RoFormer model in the GGUF format to the `steMPC Models` folder on a drive in your MPC. It shows up in **MODELS**
about 15 seconds later, without a restart, and you select it like any other. Nothing is downloaded, so the MPC
doesn't need internet.

For now these have to be RoFormer models, because that's what steMPC's engine runs. Support for more engines is coming soon.

This works on Gen2 MPCs only. The Gen1 engine just runs the models in its list.

## What works

| | |
|---|---|
| Kind of model | BS-RoFormer or Mel-Band RoFormer |
| File | `.gguf`, made for [BSRoformer.cpp](https://github.com/chenmozhijin/BSRoformer.cpp) |
| Number format | FP16 or BF16. Q8, Q5 and Q4 files don't work |
| Stems | up to 6 |
| Audio | 44.1 kHz stereo, which nearly all of them are |

These pages on Hugging Face have a lot of them:
[chenmozhijin/BSRoformer-GGUF](https://huggingface.co/chenmozhijin/BSRoformer-GGUF) and
[lainlives/MelBand_BS_Roformers-GGUF](https://huggingface.co/lainlives/MelBand_BS_Roformers-GGUF).

## Copy it to the MPC

1. Download the model on your computer.
2. Connect the USB drive or SD card you use with your MPC to the computer.
3. Make a folder called `steMPC Models` on it, not inside another folder. If you've downloaded models to that drive with steMPC, it's already there.
4. Copy the `.gguf` file into it. Its name is what you'll see in the list.
5. Put the drive back in the MPC and open **MODELS**. Your models are under **All**.

If you have SSH on your MPC you can also copy straight to its internal drive:

```bash
scp my-model.gguf "root@<MPC address>:/nvme/VST2 Plugins/jhirn - VST - steMPC/models/"
```

An update of steMPC keeps your models. If you remove steMPC, models you added to a drive stay there, but everything on the internal drive goes, so copy
those first.

## Keep a copy of your models

A model you've downloaded keeps working if it's taken off Hugging Face, or if the MPC never goes online again. You just can't download it a second time,
so copy the `.gguf` files you care about to your computer. They're in `steMPC Models` on the drive you chose, or in the
`models` folder above if you chose the internal storage.

To get one back, copy it to the same folder with the same name. steMPC recognizes it and everything is as it was.

## Name the stems

The file doesn't say what its stems are, so they're called "Stem 1", "Stem 2" and so on. To give them names, put a text file with the
same name next to the model. For `my-model.gguf` that's `my-model.txt`, with the names in the order the model makes them:

```
Vocals, Drums, Bass
```

The order is usually in the model's `.yaml` file, next to `instruments`. If you don't have that, split something and listen.

Many models make one stem, and steMPC makes a second one from what's left of the sample. Name both, the model's own first:

```
Vocals, Music
```

You can do the same with a model that makes more stems but leaves something out: one extra name gets you the rest as a stem, as long as there are no more than 6.

## The first time you select it

A BF16 file is converted to FP16 when you press **Select**, because the engine is a lot faster with that. It replaces the file you
copied, and needs as much free space as the model while it's at it.

## Convert a PyTorch model

Models that only come as `.ckpt` need to be converted on a computer. You need the `.ckpt`, its `.yaml`, a copy of this repo and [uv](https://docs.astral.sh/uv/):

```bash
uv run --with torch,numpy,pyyaml,einops,librosa,gguf tools/models/convert_to_gguf.py --ckpt model.ckpt --config model.yaml --out my-model.gguf --dtype fp16
```

## If it doesn't work

| MODELS says | What to do |
|---|---|
| Nothing, it isn't in the list | Check that the name ends in `.gguf` and that it's in `steMPC Models` itself, not in a folder inside it |
| The file isn't complete | Copy it again |
| This version is too compressed | Get the FP16 or BF16 file |
| Not a BS-RoFormer or Mel-Band RoFormer model | The engine can't run that kind |
| It makes … stems: the limit is 6 | The engine could, but the screen has room for 6 |

steMPC only reads the start of the file, so a model can look fine and still fail when you split. Try it on a few seconds first: a bigger
model takes longer and needs more memory.

You remove your own models like the others, on the model's page. That deletes the file and its text file.

Check the license yourself. steMPC doesn't know it, so it says "Unknown".
