# Virtio Sound Driver film

> Driver loads, one tone plays, then the test results appear. The film runs for 60 seconds.

Run from the project folder in PowerShell.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh test'
```

The capture builds in a temporary folder. It runs the whole test gate on fresh guests, then records the opening tone and the two player take. The guest runner sends all sound to files or private test sinks. It opens no window. The render uses text from the live terminal. The opening waveform follows the audio from the same recording. The film audio contains only the opening tone. The speech test appears as scores on screen.

The media and image text tools come from Ubuntu packages extracted into a temporary folder. The capture here fetched 65.8 MB from the Ubuntu 24.04 archive. Set `VSND_FILM_TOOLS` to the `usr` directory of an existing extraction to reuse it.

To keep the source captures for a render retry, run these commands. Use a new temporary directory for each recording run.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh record /tmp/vsnd-film-record'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh render /tmp/vsnd-film-record'
```

All final media goes to `D:\Projects\qnx-entries\_data\qnx-virtio-snd\film\`.

| File | Joined time | View |
| --- | --- | --- |
| `01-tone.mp4` | 0:00 to 0:10 | Fresh boot, driver and tone |
| `02-record.mp4` | 0:10 to 0:18 | T3 capture from the device |
| `03-mix.mp4` | 0:18 to 0:30 | T4 two players, volume and mute |
| `04-recovery.mp4` | 0:30 to 0:42 | T6 player stop, service restart and device reset |
| `05-speech.mp4` | 0:42 to 0:50 | T7 word error scores |
| `06-gate.mp4` | 0:50 to 1:00 | All eight test rows green |
| `virtio-sound.mp4` | 0:00 to 1:00 | All six clips in order |

Import `captions.srt` alongside the joined film. The evidence folder also holds the captions, the word report and three stills from the film. The stills show the first tone at 0:06, both players at 0:22 and the green test table at 0:54.

The check reads a frame every two seconds and saves the words it finds in `evidence/film/word-check.txt`. It checks the joined clip order, the recorded tone, caption times and stills. The image tests cover a blocked word and a clean frame.
