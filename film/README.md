# Virtio Sound Driver film

The opening shows a fresh QNX guest. The shell shows `uname -a`, starts the sound service, reads `vsnd-info` and plays the first tone. The same terminal session continues through recording, the mixer, recovery and speech. The only card is the final table.

| Clip | What was captured |
| --- | --- |
| `01-tone.mp4` | The first ten seconds of the guest terminal. The 440 Hz tone comes from the live device. |
| `02-record.mp4` | T3 uses `arecord` to save six seconds. A separate private input sends the test tone. The file check confirms 288000 frames at 440 Hz. |
| `03-mix.mp4` | T4 shows two active players. The clip carries both tones at full volume, then both at lower volume, then silence after mute. |
| `04-recovery.mp4` | T6 shows the player kill, the sound service restart and the card unmount that resets the device. The monitor confirms the reset and the clip carries a new tone after each action. |
| `07-chime.mp4` | The guest reboots from the disk with the warning service installed. The shell shows the boot time, startup log, boot hook, playback group 51700 and service priority. The clip carries the ding and the warning that cuts in. The probe shows that another user cannot open playback. |
| `05-speech.mp4` | T7 plays and transcribes the recorded speech on the guest. The word check in WSL compares the transcript with the known words. The guest displays the score and plays the captured speech back. |
| `06-gate.mp4` | The eight result rows come from a separate fresh run of the full gate. |

The terminal capture preserves the output bytes and their times. The render replays them as the guest printed them. It cuts idle time during the speech check. A private sound sink records the guest device into a WAV file throughout each take. The first prompt aligns the sound with the screen. Both use the same cuts. Gain reduction keeps the final peak at or below −3 dBFS. The only voice is the speech used by the check.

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

To record only the chime scene and rebuild from the saved source for the other clips, run these commands.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh chime /tmp/vsnd-chime-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh render /mnt/d/Projects/qnx-entries/_data/qnx-virtio-snd/film/source /tmp/vsnd-chime-take'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
```

The boot script assigns playback to group 51700. The recording shell reads the boot evidence and lists the playback permissions before sending the first request. The log can be empty after a clean startup. Its listing and the installed boot hook are visible in the scene.

The joined film is `virtio-sound.mp4` in `D:\Projects\qnx-entries\_data\qnx-virtio-snd\film\with-chime\`. The `source` folder there holds the original terminal captures, device WAV files, cut marks, gate results and the two file checks. Pass this folder as the only argument after `render` to rebuild from both saved takes.

The live clips show one line captions. `evidence/film/captions.srt` holds the text and exact times. The evidence stills show the first tone, both players, playback after the reset and the chime scene. The recovery still keeps the original `06-gate.png` name. The word check saves the text from a frame every two seconds. The film check also verifies the clip order, sound cues, exact caption times and still pixels. The chime check reads all four steps on screen and measures the four recorded tones in the scene and the joined film.
