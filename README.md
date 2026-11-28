# Nether Bedrock Cracker — C++ / Windows 7

A C++14 port of the search engine from [19MisterX98/Nether_Bedrock_Cracker](https://github.com/19MisterX98/Nether_Bedrock_Cracker). Finds Minecraft Nether world seeds using observed Bedrock positions on both the roof and floor.

This repository contains a native command-line port; the original Rust/iced GUI has not yet been recreated. No Rust runtime or external library is required.

## Download

The latest successful GitHub Actions run publishes a ZIP artifact named `BedrockCracker-Windows-7` containing:
- `BedrockCracker-Windows-x64.exe` — 64-bit Windows
- `BedrockCracker-Windows-x86.exe` — 32-bit Windows

Open the [Actions page](https://github.com/harby111/BedrockCracker-JavaEdition/actions), select the latest successful **Windows 7 compatible builds** run, then download the artifact from its Artifacts section.

## Windows 7 builds

The C++ code targets the Windows 7 API (6.1) and C++14. GitHub Actions cross-compiles 32-bit and 64-bit executables with MinGW-w64 and statically links the runtime. Windows 7 SP1 is the intended target; verify the produced executable on the actual Windows 7 PC before relying on it.

### Build yourself with MinGW-w64

Install MinGW-w64 and add its `bin` folder to PATH, then run:

```bat
build_windows7.bat
```

Output: `build\\BedrockCracker.exe`.

### Build with CMake

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Getting started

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

The program uses the detected CPU thread count by default. To specify it, add `--threads 2` (for example, on a dual-core CPU).

**Important:** If the estimate is at least one billion, the program displays a warning and asks for confirmation before starting. Type `y` to continue or press Enter to cancel. You can bypass this prompt with `--yes`, but this is not recommended for large estimates.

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

The estimate multiplies the approximate pass probability of each supplied block constraint across the 48-bit seed space. It is a rough expected candidate count, **not a guaranteed number of final valid world seeds or a runtime prediction**. The real count can differ because filters are not perfectly independent and the final world-seed conversion adds further constraints. More useful Bedrock observations generally reduce the estimate substantially.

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
