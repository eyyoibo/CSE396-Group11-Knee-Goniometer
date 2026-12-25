# Recordings on the board

The ESP32 records both encoder angles in its own flash memory, without a phone or a computer. A
phone that connects later fetches the recordings. The board deletes one only after the phone has
read back its copy and sent the checksum of the whole recording. The camera is not part of this.

**Status.** The storage, the frames, both ends of the transfer and the phone app are tested on a
computer with a simulated flash and a simulated board. The firmware part (`recorder.c`) has **never
run on a board** and was not compiled with ESP-IDF where it was written; the CI job "ESP32 firmware"
does that. The [hand tests](#hand-tests-on-a-real-board) at the end are open.

| Part | Where |
|---|---|
| Format, storage, frames, both ends of the transfer | `core/include/kg/board_log.h`, `core/src/board_log*.c` |
| Sampling, button, LED, flash access | `module1_hardware_encoder/src/recorder.c`, options in `include/config.h` |
| Phone: transfer, files, screen | `module4_mobile_app/src/board/`, `src/screens/device/BoardRecordingsPanel.tsx` |
| Simulated board of the phone app | `module4_mobile_app/src/data/SimulatedBoard.ts` (the same C code) |
| Tests | `tests/core/test_board_log.c`, `test_board_log_transfer.c`, `module4_mobile_app/src/board/__tests__/` |

## Using it

* **Start and stop:** press the BOOT button shortly, or use "Recordings on the device" on the Connect
  tab of the phone app. A recording goes on when the phone leaves.
* **LED (GPIO2):** one flash per second = recording; two short flashes every two seconds = memory
  full or not usable.
* **Do not hold BOOT while the board starts.** It then waits for a new firmware.
* **Capacity:** 50 samples per second for about 2.5 to 3.5 hours; the movement decides, because
  only changes are stored (4.1 bytes per sample with the test signal).
* **Memory full:** the recording ends and is kept. Nothing is ever overwritten.
* **First upload after this change:** delete `module1_hardware_encoder/sdkconfig.esp32dev` once, or
  the old settings stay in force. The upload also writes the new partition table. The Bluetooth
  pairings (`nvs`) keep their place.

### Start time

The board has no clock. It stores the number of its start and the time since then. A host sends
the time of day with every connection, and from it the board derives when a recording began, but only
for recordings of the same start: how long it was switched off, nobody knows. Everything else is
shown as "Start time unknown"; the phone then files the session under the time of the transfer with
the task `start-unknown`.

### Personal data

The board stores counts, settings, numbers and times. The phone asks for a subject code only when it
saves a recording, and never sends it to the board. A test checks every line that is sent.

## Storage

`partitions.csv` gives the app 1.5 MB and the recordings 2.4 MB (624 sectors of 4 KB). A sector:

| Offset | Content |
|---|---|
| 0 | Marker, 4 bytes: *erased*, or 0 = *deleted* |
| 4 | Header, 64 bytes: recording number, random number, index, writing order, start number, start time, settings (zero, direction, ratio, clamp), samples before, CRC-32 |
| 68 | Blocks: type, length, payload, CRC-32. Samples (counts, as differences), changed settings, end |

* A block is written about once a second. **A power cut costs at most the last second**; there is no
  end block then, and the recording is shown as interrupted.
* The marker is written after a sector was erased completely. A half-erased sector is never used.
* Deleting sets markers to 0. The first one decides; after a power cut the next start finishes it.
* Sectors are used in turn, so that all wear equally.
* Raw counts and settings are stored, not angles. The host computes the angles with the function
  the firmware uses.

## Sampling and the live stream

While the flash erases (tens of milliseconds, at worst some hundred) or programs (about a
millisecond), the ESP32 can only run code that lies in RAM: all tasks stand still.

* **The recording does not notice.** A hardware timer interrupt in RAM reads the counters, and a ring
  in RAM holds 5 seconds of samples. The counters themselves are hardware.
* **The live stream pauses for that time.** During a recording this is about a millisecond once a
  second. Sectors are erased in advance, when nothing is recorded, streamed or fetched. Only if no
  erased sector is left, one is erased during a recording; the stream then has a gap that the host
  sees in the sequence numbers and time stamps.
* During a transfer the recording frames take what the live stream leaves over.

## Transfer

Commands are text lines like the settings. None contains `Z`, `S` or `P`, which act at once, and all
fit the 32-byte line buffer. Older firmware ignores them; the phone notices the silence.

| Line | Meaning |
|---|---|
| `L` | Status and list |
| `B`, `E` | Begin and end a recording |
| `Q<id>,<first>,<count>` | Send sectors; count 0 stops |
| `X<id>,<checksum>` | Delete; 8 hexadecimal digits over all sectors |
| `T<ms>` | Time of day, milliseconds since 1970 |

Answers are frames: `0x7E`, type, length, payload, CRC-32. The bytes `0x7E`, `0x7D` and `0xAA` are
escaped, so a frame never contains `0xAA`, the first byte of a live packet. Every existing packet
parser skips frames without a CRC error; the 28-byte packets are unchanged.

The host takes sectors strictly in order and asks again for whatever is missing or damaged. The random
number in every sector keeps two recordings with the same number apart. The phone then works in this
order, so that at every moment a complete copy exists:

1. store each sector in a file of its own with a CRC,
2. save the sessions (CSV, at most one hour each),
3. read sectors and sessions back and compare them,
4. note in a ledger that the recording is saved,
5. send `X` with the checksum of what was read back.

With "Keep on the device" step 5 waits for the user. It also waits if the board could not read a part
of the recording. If only the answer to `X` is lost, the ledger prevents a second copy.

## Decisions after a second opinion

Taken over: the order erase, check, marker, header; limits on every length read from the flash; a
sector that fails is left out until the next start; the sector written last is erased last, because
it shows where to go on; the interrupts of timer and counters in RAM (`sdkconfig.defaults`); a write
that Bluetooth refuses gets no event and must not be waited for.

Not taken over: a random number instead of the checksum for deleting, because it proves nothing about
the copy; samples of a fixed size, which halve the capacity; pausing the live stream during a
transfer; a separate task for sending, because counting the unfinished writes is enough.

## Hand tests on a real board

Only a board can show these:

1. It compiles, starts, and the log says "624 of 624 sectors free". Existing pairings still work.
2. BOOT starts and stops a recording; the LED flashes as described. Power-on with the LED attached
   works, and the upload still works.
3. Turn an encoder by hand during a recording of 10 minutes with the live stream on. The log must say
   "0 lost". Compare the fetched recording with the live recording of the phone.
4. Watch the live stream (Link health) during a recording: how long are the gaps? Repeat with a
   memory that was filled and deleted just before, so that sectors have to be erased.
5. Pull the power during a recording, a transfer and a deletion, several times. Every older recording
   must still be there and complete.
6. Walk out of range during a transfer, come back, press Fetch: it goes on where it stopped.
7. Fill the memory once (about 3 hours): how long does it last, and how long does the transfer take?
8. Free memory and stack: the board must run for hours with Bluetooth, recording and transfer.
9. The desktop program and the previous version of the phone app work as before.
10. Send `F1000` during a recording: the firmware restarts the counters then, so the angle can jump.
