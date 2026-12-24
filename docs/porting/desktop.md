# Porting Log: Core, Tools, Module 1 and Module 2

Progress of the move from Python to C and C++ for the parts owned by the desktop
branch (`refactor/c-cpp-desktop`). The camera and mobile parts are in
`vision_mobile.md`. The Python code of `bec4aea` is the reference; it stays in the
repository until both branches are finished.

## Stages

- [x] 1. Skeleton, `protocol`, `commands`, `one_euro`, camera contract, CI
- [ ] 2. The rest of the desktop part of libkg
- [ ] 3. Console tools
- [ ] 4. Module 2 interface (Qt 6 Widgets)
- [ ] 5. 3D view (OpenGL)
- [ ] 6. Closing

## Modules

| Python | C / C++ | Python calls C | Reference data |
|---|---|---|---|
| `shared/packet_parser.py` | `core/src/protocol.c` (and `packet_core.c`) | yes | `packets.txt`, `stream.txt` |
| `shared/device_commands.py` | `core/src/commands.c` | yes | `commands.txt` |
| `body_motion.py`: `OneEuroFilter` | `core/src/one_euro.c` | yes | `one_euro.txt` |
| `landmark_filter.py`: `OneEuroFilter` | `core/src/one_euro.c` | no, Module 3 is ported on the vision branch | `one_euro.txt` |

## Tests

| Python test | C / C++ test |
|---|---|
| `shared/test_packet_parser.py`: valid packet, header, CRC, length | `core/test_protocol.c`: `test_golden_packets`, `test_each_defect_has_its_own_status` |
| ... `test_find_packet_start_in_buffer` | `test_find_header` |
| ... `test_angle_values_in_range`, `TestAngleSanityBounds` | `test_plausible_angles` |
| ... `test_compute_crc16_check_value` | `module1_hardware_encoder/test_packet_core.c`: `test_crc16_reference_vector` |
| `shared/test_packet_stream_decoder.py`: whole, byte by byte, garbage, corrupt, trailing header byte | `core/test_protocol.c`: `test_golden_stream` (first five streams of `stream.txt`) |
| ... `test_reset_clears_state` | `test_reset_clears_buffer_and_counters` |
| `shared/test_device_commands.py`: builders, limits, `parse()`, `describe()` | `core/test_commands.c`: `test_golden_commands` |
| ... `test_upper_bound_matches_the_firmware` | `test_limits_match_the_firmware` |
| ... `test_every_builder_output_parses_back` | `test_every_builder_output_parses_back` |
| `test_body_motion.py`: `TestOneEuroFilter` | `core/test_one_euro.c`: `test_still_input_is_smoothed_and_fast_input_followed`, `test_result_does_not_depend_on_the_frame_rate` |
| `test_body_motion_nan.py`: filter | `test_not_a_number_leaves_the_state_alone` |
| `test_body_motion_nan.py`: held joint | stage 2, with `body_motion` |

## Differences from the Python code

| What | Python | C | Why |
|---|---|---|---|
| NaN in the filter of the 3D figure | stayed in the filter until a reset | passed through, state kept | Bug; fixed in Python first, in its own commit |
| Digit separators in commands (`R5_0`) | read as 50 | refused | The firmware would read 5. No program sends this |
| Non-ASCII digits and spaces in commands | accepted | refused | Side effect of Python's `int()` and `strip()` |

The two One Euro filters gave identical output for identical parameters. They
differed in their default parameters and in a sample without a time step: Module 3
ignores it (`KG_ONE_EURO_HOLD`), Module 2 restarts from it (`KG_ONE_EURO_RESTART`).

Known and left alone: the firmware's own parser accepts trailing text (`R50abc`,
`C1x`) and refuses lowercase letters; libkg, like the Python code, does the
opposite. The hosts only send lines that both accept.

## Camera contract

`kg_vision/pose_stream.hpp` was reviewed and accepted by the vision branch. Agreed:

- Every `std::string` is UTF-8 (paths, messages, camera labels). The interface
  converts with `QString::toUtf8()` / `fromUtf8()`; a path with a letter such as
  "ğ" belongs in the tests of stage 4.
- `read()` throws `std::runtime_error` when the camera is gone for good; the
  interface shows the message and stops the camera thread.

## Third-party code

None added so far. Build tools and Qt come from MSYS2 packages; nothing is copied
into the repository.

## Not verified

- Firmware: compiled with PlatformIO after `packet_core.c` moved, not run on a board.
- Linux: only the CI jobs build there.
