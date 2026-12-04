# Virtio Sound Driver film

The film opens on a live terminal. One line stays on screen for the first ten seconds. A car warning cuts in while other sound plays. The viewer hears the warning cut off the seatbelt chime.

The finished cut is [virtio-sound.mp4](../evidence/film/virtio-sound.mp4), 108 seconds. All its scenes were recorded on main commit `5a8c13f` on 4 Dec 2026, on QEMU test machines. The closing table is a summary of the film run: one fresh whole test run recorded for the film, with all 11 rows green ([film run results](../evidence/film/film-run.md)). The written whole test run that the README and draft cite is a separate run on commit `8c007f3` ([gate record](../evidence/gate-8c007f3.md)). Driver, test, tool and script files are the same at both commits.

| Clip | What was captured |
| --- | --- |
| `07-chime.mp4` | The terminal shows that the sound service started at boot. A short test chime plays. Then the warning interrupts the seatbelt chime. The access check shows that another user cannot open playback directly. |
| `01-tone.mp4` | A fresh guest loads the driver and plays a tone. |
| `02-record.mp4` | The driver records a tone sent from a private input. The file check confirms the sample count and pitch. |
| `03-mix.mp4` | The guest plays two tones at once. The clip carries both tones at full volume, both at lower volume, and then silence after mute. |
| `04-recovery.mp4` | A new tone plays after the test stops the player, restarts the sound service and resets the device. |
| `05-speech.mp4` | The test compares the words in the recording with the original words. The guest displays the score and plays back the recording. |
| `06-gate.mp4` | The full film closes with eleven results from one fresh run and the recorded commit. |

The render replays the terminal as the guest printed it. It cuts idle time during the speech check. A private sound sink records the sound device to a WAV file. The first prompt aligns the sound with the screen. Both use the same cuts. Gain reduction keeps the final peak at or below −3 dBFS. The only voice comes from the speech test.

The picture has the black QNX terminal on the left and a mixer on the right. Every mixer value is a real reading. The two level bars and the peak numbers are measured from the sound the film carries, one reading per frame. The sound clients, device rate and volume rows are read from what the guest itself printed (`vsnd-info` and `amixer`). A row stays out of the picture until the guest has printed its value. The film was drawn again on 4 Dec 2026 from the saved takes with this look. The sound, the terminal text, the caption words and the clip times did not change.

Run from the project folder in PowerShell.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh test'
```

WSL uses its installed media, text reading and terminal capture tools. Each recording uses a private session for sound. The recorder opens no window and sends sound only to private files and sinks. Record from the current main commit.

To keep the original capture for a render retry, use a new directory.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh record /tmp/vsnd-live-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh render /tmp/vsnd-live-take'
```

To record only the chime scene and rebuild from the saved source for the other clips, run these commands.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh chime /tmp/vsnd-chime-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh render /mnt/d/Projects/qnx-entries/_data/qnx-virtio-snd/film/warning-first/source /tmp/vsnd-chime-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
```

The opening terminal reads the startup log and displays the playback permissions before sending the first chime request. The log can be empty after a clean startup. Its listing and the startup command are visible in the scene.

The review film is `D:\Projects\qnx-entries\_data\qnx-virtio-snd\film\warning-first-review\virtio-sound.mp4`. Its `source` folder holds the live takes, cut marks and recorded commits. The full render also needs `gate.txt` and `gate-commit.txt` from a complete passing run on the same commit. It writes the full film to the sibling `warning-first` folder.

The live clips show one line captions. `evidence/film/captions.srt` holds the review text and exact times. The current stills show the warning, the first tone, both players and playback after the reset. The `06-gate.png` still comes from the current film. The gate, live and chime scenes were all recorded on commit 5a8c13f on 4 Dec 2026, and the closing frame names that commit. A later commit changed only the render tool: a sound cue that fell 0.009 s before the first frame of its clip, from rounding to whole frames, now stays on that frame. The film is [virtio-sound.mp4](../evidence/film/virtio-sound.mp4). The word check saves the text from a frame every two seconds. The full film check also reads all eleven results in the closing frame.
