# MShush

I made MShush because I could still hear my room when I sang in FL Studio. Turning up the noise gate cut off some of my quieter words.

![MShush plugin preview](docs/screenshot.png)

## How it works

MShush listens to your room for two seconds and remembers how loud the noise is at different pitches. While you sing, it turns down the parts that sound like that noise. You can click **Noise only** to hear what it takes away.

## Quick setup

1. Download [MShush-1.0.0-win64.zip](https://github.com/stefanovic000/MShush/releases/latest), unzip it and copy `MShush.vst3` into `C:\Program Files\Common Files\VST3`.
2. In FL Studio, scan for plugins and add **MShush** to your vocal mixer track.
3. Click **Learn room**, stay quiet for two seconds, then sing.

If you hear bits of your voice in **Noise only**, turn **Reduce** down or **Protect** up. Switch **Noise only** off to hear your voice again.

## Build

On Windows, install MSYS2 UCRT64 with GCC and put its bin folder on your PATH. Run these commands in PowerShell.

```powershell
git clone --recurse-submodules https://github.com/stefanovic000/MShush.git
cd MShush
./scripts/build.ps1
```

The script builds the plugin in `build/` and runs the tests.
