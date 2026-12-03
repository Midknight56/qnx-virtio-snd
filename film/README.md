<<<<<<< HEAD
# Virtio Sound Driver film
=======
# Virtio Sound film
>>>>>>> piece/Z3b

The opening shows a fresh QNX guest. The shell shows `uname -a`, starts the sound service, reads `vsnd-info` and plays the first tone. The same terminal session continues through recording, the mixer, recovery and speech. The only card is the final table.

| Clip | What was captured |
| --- | --- |
| `01-tone.mp4` | The first ten seconds of the guest terminal. The 440 Hz tone comes from the live device. |
| `02-record.mp4` | T3 uses `arecord` to save six seconds. A separate private input sends the test tone. The file check confirms 288000 frames at 440 Hz. |
| `03-mix.mp4` | T4 shows two active players. The clip carries both tones at full volume, then both at lower volume, then silence after mute. |
| `04-recovery.mp4` | T6 shows the player kill, the sound service restart and the card unmount that resets the device. The monitor confirms the reset and the clip carries a new tone after each action. |
| `05-speech.mp4` | T7 plays and transcribes the recorded speech on the guest. The word check in WSL compares the transcript with the known words. The guest displays the score and plays the captured speech back. |
| `06-gate.mp4` | The eight result rows come from a separate fresh run of the full gate. |

The terminal capture preserves the output bytes and their times. The render replays them as the guest printed them. It cuts idle time during the speech check. A private sound sink records the guest device into a WAV file throughout the take. The first prompt aligns the sound with the screen. Both use the same cuts. A single gain reduction keeps the final peak at or below −3 dBFS. The only voice is the speech used by the check.

Run from the project folder in PowerShell.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh test'
```

WSL uses its installed `ffmpeg`, `ffprobe`, `tesseract`, `asciinema`, Pillow and DejaVu fonts. The private audio server uses the same local setup as T3. The recorder opens no window and sends sound only to private files and sinks.

To keep the original capture for a render retry, use a new directory.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh record /tmp/vsnd-live-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh render /tmp/vsnd-live-take'
```

The joined film is `virtio-sound.mp4` in `D:\Projects\qnx-entries\_data\qnx-virtio-snd\film\`. The `source` folder there holds the original terminal capture, device WAV, cut marks, gate results and the two file checks.

The live clips show one line captions. `evidence/film/captions.srt` also holds the text and exact clip times. The evidence stills show the first tone, both players and playback after the reset. The third still keeps the original `06-gate.png` name. The word check saves the text from a frame every two seconds. The film check also verifies the numbered clips, sound cues, exact caption times and still pixels.
