# Nether Bedrock Cracker — C++ / Windows 7

A C++14 port of the search engine from [19MisterX98/Nether_Bedrock_Cracker](https://github.com/19MisterX98/Nether_Bedrock_Cracker). Finds Minecraft Nether world seeds using observed Bedrock positions on both the roof and floor.

This repository includes the C++14 search engine, a native Windows desktop GUI, and the original command-line interface. The GUI uses the Windows API directly, so it does not need Qt, Rust, or a separately installed UI framework.

## Download

The latest successful GitHub Actions run publishes a ZIP artifact named `BedrockCracker-Windows-7-GUI` containing four executables:
- `BedrockCracker-GUI-Windows-x64.exe` — desktop GUI for 64-bit Windows
- `BedrockCracker-Windows-x64.exe` — command-line engine for 64-bit Windows
- `BedrockCracker-GUI-Windows-x86.exe` — desktop GUI for 32-bit Windows
- `BedrockCracker-Windows-x86.exe` — command-line engine for 32-bit Windows

**Keep the GUI and CLI files together in the same folder.** The GUI starts the matching CLI executable automatically.

A second artifact named `BedrockCracker-Windows-7-GUI-Core2` is also published. It contains an x64 CLI built specifically for Intel Core 2–class CPUs (including the Pentium E5300), plus the matching x64 GUI. Use this package on the E5300. The regular artifact remains the compatibility choice for other x64 and x86 PCs. Do not copy the Core 2 CLI into a generic package intended for older processors.

Open the [Actions page](https://github.com/harby111/BedrockCracker-JavaEdition/actions), select the latest successful **Windows 7 compatible builds** run, then download the artifact from its Artifacts section.

## Windows 7 builds

The C++ code and GUI target the Windows 7 API (6.1) and C++14. GitHub Actions cross-compiles both CLI and GUI for 32-bit and 64-bit Windows with MinGW-w64 and statically links the runtime. Windows 7 SP1 is the intended target; verify the produced executable on the actual Windows 7 PC before relying on it.

### Build yourself with MinGW-w64

Install MinGW-w64 and add its `bin` folder to PATH, then run:

```bat
build_windows7.bat
```

Outputs:
- `build\\BedrockCracker.exe`
- `build\\BedrockCracker-GUI.exe`

### Build with CMake

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Getting started with the GUI

1. Extract the ZIP to one folder. Keep the GUI and its matching CLI engine together.
2. Open `BedrockCracker-GUI-Windows-x64.exe` (64-bit) or `BedrockCracker-GUI-Windows-x86.exe` (32-bit).
3. Add your bedrock positions: paste them into the editor, click **Open...**, or drag a `.txt` file onto the window. Click **Example** to see the format.
4. The editor validates every line as you type and shows how many roof/floor and bedrock/other blocks you have. The **Estimated candidates** line updates automatically.
5. Choose the options on the right: threads (0 = automatic), Vanilla or Paper generation, world or structure seeds, max results, an optional seed list, and where to save results. Enable **Use GPU (OpenCL, experimental)** to try hybrid CPU/GPU filtering when a compatible OpenCL GPU driver is installed. This option applies only to full 48-bit searches.
6. Press **Start search**. The progress bar shows percentage, elapsed time and ETA. **Stop** ends the search.
7. Seeds appear live in the **Results** tab. Double-click a seed (or use **Copy selected / Copy all**) to copy it.

Settings and your last positions are remembered in `%APPDATA%\\NetherBedrockCracker`. Searches that estimate over one billion candidates ask for confirmation first. The GUI runs the engine at below-normal priority by default so the PC stays responsive (switch it off in the options).

## Getting started with the command line

1. Extract the downloaded ZIP to a folder, for example `C:\\BedrockCracker`.
2. Create a text file named `positions.txt` in that folder.
3. Put the observed Nether Bedrock coordinates in the file, one block per line. Example:

```text
-1 123 -7 Bedrock
-1 123 -9 Bedrock
-2 123 -11 Bedrock
23 4 -92 Bedrock
24 4 -92 Bedrock
25 4 -92 Bedrock
```

4. Open Command Prompt in that folder (File Explorer address bar: type `cmd` and press Enter).
5. First estimate the search size:

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --estimate
```

6. If the estimate is reasonable, start a full scan:

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --save results.txt
```

To try experimental hybrid CPU + GPU filtering (requires an OpenCL-compatible GPU and driver):

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --threads 2 --gpu --save results-gpu.txt
```

The program uses the detected CPU thread count by default. To specify it, add `--threads 2` (for example, on a dual-core CPU).

**Important:** If the estimate is at least one billion, the program displays a warning and asks for confirmation before starting. Type `y` to continue or press Enter to cancel. You can bypass this prompt with `--yes`, but this is not recommended for large estimates.

## Performance builds

The workflow publishes two packages:

- `BedrockCracker-Windows-7-GUI`: general x64 and x86 builds.
- `BedrockCracker-Windows-7-GUI-Core2`: x64 build compiled with `-march=core2 -mtune=core2`, for Core 2–class processors such as the Pentium E5300.

The experimental GPU path uses OpenCL 1.1 at runtime and loads `OpenCL.dll` from the installed graphics driver. It does not require the CUDA Toolkit or OpenCL SDK at build time. The GPU executes the same 13-level primary filter tree; surviving candidates are passed to the existing CPU cross-check. CPU workers and the GPU worker claim non-overlapping batches dynamically, so the split is based on actual worker throughput rather than a fixed 50/50 division. If OpenCL is missing, the kernel fails to build, the driver reports an error, or the GPU output buffer overflows, the affected batch is rechecked by the CPU before the search continues. This is intentionally experimental, and performance is hardware- and workload-dependent.

### Measured hybrid CPU + GPU result

A real-world test on an **Intel Pentium Dual-Core E5300 (2 cores, 2.6 GHz)** with an **NVIDIA GeForce GT 610** using its **OpenCL 1.1 CUDA** driver completed a full 48-bit search with **167 positions** in approximately **6 minutes** with hybrid CPU + GPU enabled (2 CPU threads + 1 GPU worker). The same search on the CPU alone took approximately **10–11 minutes**. That is about **4–5 minutes saved**, or roughly **40–45% less elapsed time**, on this specific setup. The hybrid run completed successfully and found **1 result**.

These are measurements from one PC and one input set, not a general performance guarantee. Results will vary with the GPU, OpenCL driver, CPU, input positions, and search settings.

Both CLI builds use `-O3` and link-time optimization (`-flto`). The Core 2 package is still a native x64 executable and uses only the Core 2 instruction-set baseline; it is not an AVX build.

To compare performance fairly, run the same positions file, generation mode, output mode, and thread count with each CLI. Use `--threads 2` on a two-core/two-thread CPU, and compare the time until 100% completion. Keep the two result files separate and compare their complete contents. This repository does not contain your 167-position input, so the exact ten-minute workload must be benchmarked on your PC.

## Options

| Option | Meaning |
|---|---|
| `--blocks FILE` | Required file with block coordinates |
| `--estimate` | Show approximate candidate count for a full 48-bit scan and exit |
| `--threads N` | Worker threads for full scan; default is detected CPU count |
| `--mode normal` | Vanilla generation (default) |
| `--mode paper` | Old PaperMC generation compatibility mode |
| `--output world` | Return world seeds (default) |
| `--output structure` | Return structure seeds |
| `--seed-list FILE` | Test only the supplied seed list; does not scan all seeds |
| `--save FILE` | Save matches to a file |
| `--max-results N` | Stop after N results; 0 means unlimited |
| `--yes` | Skip the large-search confirmation prompt |
| `--gpu` | Try experimental hybrid CPU + OpenCL GPU filtering during full scans; CPU fallback is automatic |
| `--self-test` | Verify RNG, reverse RNG, and a known bedrock fixture |
| `--help` | Show help |

## Useful examples

Estimate before searching:

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --estimate
```

Full search, saving results:

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --save results.txt
```

Use two CPU threads and limit output to 100 matches:

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --threads 2 --max-results 100 --save results.txt
```

Test an existing list of candidate seeds (no full scan):

```bat
BedrockCracker-Windows-x64.exe --blocks positions.txt --seed-list seeds.txt --save matches.txt
```

Check the included six-position regression fixture:

```bat
BedrockCracker-Windows-x64.exe --blocks examples\\six_positions_test.txt --seed-list examples\\seedlist.txt --save matches.txt
```

Run the internal test:

```bat
BedrockCracker-Windows-x64.exe --self-test
```

## Input files

Block positions use one row per block:

```text
X Y Z Bedrock
X Y Z Other
```

The type is optional and defaults to Bedrock. Use Other to mark a non-bedrock block. Valid Y-levels are 1–4 (Nether floor) and 123–126 (Nether roof). Blank lines and lines starting with # are ignored. Up to 200 rows are accepted.

Seed lists are decimal seeds, one per line. Signed and unsigned 64-bit values are supported.

## Understanding the estimate

The estimate multiplies the approximate pass probability of each supplied block constraint across the 48-bit seed space. It is a rough expected candidate count, **not a guaranteed number of final valid world seeds or a runtime prediction**. The real count can differ because filters are not perfectly independent and the final world-seed conversion adds further constraints. More useful Bedrock observations generally reduce the estimate substantially. If the displayed estimate is <1 (rounded down), this does not by itself mean the coordinates contradict one another; it means the estimated expected count is below one.

For example, the six sample positions are intentionally too few for a useful full scan. Use `--estimate` to see the warning before you decide.

## Notes

- Gather positions from both Nether roof and floor to reduce the candidate count.
- Y-levels 4 and 123 are especially useful.
- The calculation applies to Nether generation in Minecraft 1.18 and later, not the Overworld.
- A full 48-bit scan may take a long time. Use `--seed-list` to test existing candidates and `--save` for long scans.

## Testing

Run `BedrockCracker.exe --self-test` or `ctest --test-dir build -C Release --output-on-failure`.

## License and attribution

The port is derived from the LGPL-3.0 `bedrock_cracker` library by 19MisterX98. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md). The Java RNG reversal routine is translated from the MIT-licensed `next_long_reverser` 0.1.0 crate.
