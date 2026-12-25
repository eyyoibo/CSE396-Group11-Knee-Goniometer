# Porting Log: Core, Tools, Module 1 and Module 2

Progress of the move from Python to C and C++ for the parts owned by the desktop
branch (`refactor/c-cpp-desktop`). The camera and mobile parts are in
`vision_mobile.md`. The Python code of `bec4aea` is the reference; it stays in the
repository until both branches are finished.

## Stages

- [x] 1. Skeleton, `protocol`, `commands`, `one_euro`, camera contract, CI
- [x] 2. The rest of the desktop part of libkg
- [x] 3. Console tools
- [ ] 4. Module 2 interface (Qt 6 Widgets)
- [ ] 5. 3D view (OpenGL)
- [ ] 6. Closing

## Modules

| Python | C / C++ | Python calls C | Reference data |
|---|---|---|---|
| `shared/packet_parser.py` | `core/src/protocol.c` (and `packet_core.c`) | yes | `packets.txt`, `stream.txt` |
| `shared/device_commands.py` | `core/src/commands.c` | yes | `commands.txt` |
| `body_motion.py`: `OneEuroFilter` | `core/src/one_euro.c` | yes | `one_euro.txt` |
| `analysis_engine.py`: statistics | `core/src/agreement.c` | yes | `agreement.txt` |
| `analysis_engine.py`: PNG export | stage 4, drawn with `QPainter` | - | - |
| `comparison.py` | `core/src/comparison.c` | yes | `comparison.txt` |
| `link_stats.py` | `core/src/link_stats.c` | yes | `link_stats.txt` |
| `csv_logger.py`: file name, rows | `core/src/session_csv.c` | yes | `session_csv.txt` |
| `csv_logger.py`: writing the file | stage 4, with the recording | - | - |
| `body_motion.py`: the rest | `core/src/body_motion.c` | yes | `body_motion.txt` |
| `figure3d.py`: legs, poses, orbit camera, dragging | `core/src/figure.c` | yes | `figure.txt` |
| `figure3d.py`: lists of bones, balls, floor and shadow | not ported: nothing draws them, the 3D character replaced that figure | no | - |
| `pose_retarget.py` | `core/src/retarget.c` | yes | `retarget.txt` |
| `synthetic_data_generator.py`: squat, counts, packet | `core/src/synthetic.c` | no | `synthetic.txt` |
| ... command line, serial port, TCP server | `tools/synthetic_generator.c` | no | - |
| `scripts/module1_bench_test.py`: parsing, grading | `tools/common/bench_grade.c` | no | `bench.txt` |
| ... reader thread; steps, live view, summary | `tools/common/bench_reader.c`; `tools/bench_test.c` | no | - |
| `scripts/serial_monitor.py` | `tools/serial_monitor.c` | no | - |
| pyserial, `argparse` in these tools | `tools/common/serial_port_*.c`, `options.c` | - | - |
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
| `test_body_motion_nan.py`: held joint | `core/test_body_motion.c`: `test_joint_without_a_position_is_held` |
| `test_analysis_engine.py`: errors, Bland-Altman, NaN, empty | `core/test_agreement.c`: `test_known_values`, `test_missing_values_are_left_out`, `test_golden_agreement` |
| ... `TestPeakDiscrepancy`; `test_comparison.py`: `TestSessionPeakDiscrepancy` | `test_peak_follows_the_encoder`, `test_golden_agreement` |
| ... `test_sliding_window_updates` | `core/test_comparison.c`: `test_window` (the window is by time) |
| ... `TestBlandAltmanExport` | stage 4 |
| `test_analysis_engine_infinity.py` | `test_missing_values_are_left_out` |
| `test_comparison.py`: `TestEncoderHistory` | `core/test_comparison.c`: `test_golden_comparison` (jitter), `test_interpolation_and_range`, `test_no_interpolation_across_a_gap`, `test_restart_clears_the_history` |
| ... `TestLiveComparison` | `test_window`; session: `core/test_agreement.c` |
| ... `TestCameraPairer` | `test_sample_waits_for_the_encoder`, `test_sample_gives_up_after_the_longest_wait`, `test_pairer_refuses_no_leg_and_a_full_queue` |
| `test_link_stats.py` | `core/test_link_stats.c`: `test_losses_restarts_and_wrap`, `test_rate` |
| `test_csv_logger.py`: rows, file name, replaced characters | `core/test_session_csv.c`: `test_golden_session_csv`, `test_characters_a_file_name_cannot_have` |
| ... the written file | stage 4 |
| `test_body_motion.py`: the other classes | `core/test_body_motion.c`: one test per case, and `test_golden_body_motion` |
| `test_figure3d.py`: legs, distance, camera, dragging, `ground_offset` | `core/test_figure.c` |
| ... `TestFigureParts`, `grounded_pose_parts` | none: that code is not ported |
| `test_pose_retarget.py` | `core/test_retarget.c`; `test_parts_can_be_built_from_a_camera_pose` has none (not ported) |
| `test_stick_figure_2d.py`: `leg_points`, `distance_to_segment` | `core/test_figure.c`; `knee_angle_from_point` follows in stage 4 with the 2D figure |
| `shared/test_synthetic_data_generator.py` | `core/test_synthetic.c`: one test per case, and `test_golden_synthetic` |
| `scripts/test_module1_bench_test.py`: lines, grades | `tools/test_bench_grade.c`: `test_values_of_a_line`, `test_golden_bench` |
| `scripts/test_module1_bench_test_damaged_line.py` | `tools/test_bench_grade.c`: `test_numbers_that_do_not_fit` |

Without a Python counterpart: the whole bench test and the serial monitor with a
simulated board (`tools/test_bench_test.c`, `test_serial_monitor.c`), the generator over
a real TCP connection (`test_synthetic_generator.c`), serial traffic through a
pseudo-terminal on Linux (`test_serial_port.c`), the options (`test_options.c`); lost and corrupt packets through the decoder into the
link statistics while `seq` and `timestamp_ms` wrap (`test_damaged_stream`), the wrap
of the timestamp in the history (`test_timestamp_wrap_is_not_a_restart`), full buffers.

## Differences from the Python code

| What | Python | C | Why |
|---|---|---|---|
| NaN in the filter of the 3D figure | stayed in the filter until a reset | passed through, state kept | Bug; fixed in Python first, in its own commit |
| Infinite angles in MAE, RMSE and Bland-Altman | included, although `n` and the bias left them out | left out | Bug; fixed in Python first, in its own commit |
| Subject or task with `/`, `:` and the like | recording failed or went to a hidden NTFS stream | `-` instead of the character | Bug; fixed in Python first, in its own commit |
| Infinite image position of a hip | moved the 3D figure away until a reset | ignored | Bug that no known input triggers; fixed by the port |
| Buffers | grow without limit | fixed: 4096 packets of history, 2048 pairs in the window, 256 waiting camera samples, 1024 arrivals | No hidden allocation. At 200 Hz and 60 fps none of them fills; a full one drops its oldest entry, the camera queue refuses the newest |
| CSV row without encoder values | empty cells | refused | A row is written per encoder packet, so it cannot happen |
| Console line with an angle like `0.0.2` | ended the reader thread of the bench test | ignored | Bug; fixed in Python first, in its own commit |
| Noise of the generator | numpy's generator | splitmix64 and Box-Muller | Same distribution; a seed gives other values than in Python |
| Serial port or network error in the tools | traceback for some of them | one line, exit code 1 | The text of the system stays, pyserial's wording around it goes |
| End of the input during the bench test | traceback, or waited forever | stops like Ctrl+C | |
| Output of the tools into a file or pipe on Windows | the system's code page | UTF-8 | Same text everywhere |
| `--help` of the tools | layout of `argparse` | same content, one line per option | |
| Console line without an end (wrong baud rate) | collected without limit | printed in pieces of 4095 bytes | No unbounded buffer |
| Digit separators in commands (`R5_0`) | read as 50 | refused | The firmware would read 5. No program sends this |
| Non-ASCII digits and spaces in commands | accepted | refused | Side effect of Python's `int()` and `strip()` |

The two One Euro filters gave identical output for identical parameters. They
differed in their default parameters and in a sample without a time step: Module 3
ignores it (`KG_ONE_EURO_HOLD`), Module 2 restarts from it (`KG_ONE_EURO_RESTART`).

Known and left alone: the firmware's own parser accepts trailing text (`R50abc`,
`C1x`) and refuses lowercase letters; libkg, like the Python code, does the
opposite. The hosts only send lines that both accept.

## Console tools

`run\build_native.bat` puts them into `build\ucrt64\bin`. They need neither Python nor
MSYS2 to run. Options, output and CSV files are those of the Python tools:

| Python | C |
|---|---|
| `python scripts/module1_bench_test.py --port COM7 --side both` | `bench_test --port COM7 --side both` |
| `python scripts/serial_monitor.py --port COM5 --send S` | `serial_monitor --port COM5 --send S` |
| `python shared/synthetic_data_generator.py --tcp 127.0.0.1:9000` | `synthetic_generator --tcp 127.0.0.1:9000` |

The launchers in `run/` still start the Python tools; they change with the closing.

`tools/common/console.c` and the `tool_util.c` of the camera analysis tools both make the
arguments UTF-8 and open files with such names. They were written at the same time on
two branches; one of the two goes with the closing.

## For the mobile app

`agreement.h`, `comparison.h`, `link_stats.h` and `session_csv.h` cover what
`src/comparison/`, `LinkStats.ts` and `csv.ts` do. To watch when switching:

- Times are seconds in libkg, milliseconds in `LinkStats.ts`.
- `kg_session_csv_row(row, 3, ...)` gives the app's three decimals; the line end is up
  to the caller. A value exactly between two decimals is rounded to the even digit
  (`0.0625` is `0.062`), `toFixed()` rounds it up.
- `kg_session_file_name()` follows the desktop. `sanitizeLabel()` is stricter, and
  `sessionId()` leaves empty labels out.
- `kg_camera_pairer_next()` returns one pair per call; the pairs of the whole session
  stay with the caller, who passes them to `kg_agreement()`.
- Reading a CSV back is not in libkg: the desktop never does it.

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
- The console tools with a real serial port: only with a simulated board, on Linux also
  through a pseudo-terminal. The Win32 part was compiled and tried with missing ports.
- The console tools on macOS.
- The comparison with a real camera and real encoders: tested with the simulator and
  generated data only.
