# T8 reboot step: test change after failures

On 3 Dec 2026, a whole gate on commit da3d560 (3 active guests) had T8 red twice with exit 255. Both logs stop at
"Connection to 127.0.0.1 closed by remote host." The red logs: [red-1.txt](t8-reboot/red-1.txt),
[red-2.txt](t8-reboot/red-2.txt). The same T8 was GREEN in the 8:29 AM gate ([gate-1a2f4a0.md](gate-1a2f4a0.md)).

Cause: `tests/target/t9-chime.sh` asks the guest to shut down over ssh. The guest can close that connection while it
shuts down, and ssh then returns 255, which ended the script.

Change: that one call now carries `|| true`. Nothing else changed. The loop after it still fails the run if the guest
does not exit within 10 seconds, and the check after the reboot still needs /dev/chime and the chime service.

Results after the change, run alone outside the timing lock (this row has no time limit):

| Run | Start | Active guests | Result |
| --- | --- | ---: | --- |
| 1 | 11:15 AM | 1 | PASS ([green-1.txt](t8-reboot/green-1.txt)) |
| 2 | 11:18 AM | 2 | PASS ([green-2.txt](t8-reboot/green-2.txt)) |
| 3 | 11:21 AM | 3 | PASS ([green-3.txt](t8-reboot/green-3.txt)) |

3 of 3 passed after the change. The 2 red runs above stay counted: 2 red before the change, 3 green after.
