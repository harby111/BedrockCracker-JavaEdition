# Nether Bedrock Cracker — C++ / Windows 7

A C++14 port of the search engine from [19MisterX98/Nether_Bedrock_Cracker](https://github.com/19MisterX98/Nether_Bedrock_Cracker). Finds Minecraft Nether world seeds using observed Bedrock positions on both the roof and floor.

This repository contains a native command-line port; the original Rust/iced GUI has not yet been recreated. No Rust runtime or external library is required.

## Windows 7 builds

The C++ code targets the Windows 7 API and C++14. A GitHub Actions workflow builds 32-bit and 64-bit executables with the Visual Studio 2019 toolchain and static MSVC runtime. Windows 7 SP1 is the intended target; verify the produced executable on the actual Windows 7 PC before relying on it.

### Build with MinGW-w64

Install MinGW-w64 and add its `bin` folder to PATH, then run:

```bat
build_windows7.bat
```

Output: `build\\BedrockCracker.exe`.

### Build with Visual Studio 2019

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Usage

```bat
BedrockCracker.exe --blocks examples\\example_blocks.txt --seed-list examples\\seedlist.txt --save matches.txt
```

Options:

| Option | Meaning |
|---|---|
| `--blocks FILE` | Required file with block coordinates |
| `--threads N` | Worker threads for full scan; default is detected CPU count |
| `--mode normal` | Vanilla generation (default) |
| `--mode paper` | Old PaperMC generation compatibility mode |
| `--output world` | Return world seeds (default) |
| `--output structure` | Return structure seeds |
| `--seed-list FILE` | Test only the supplied seed list; does not scan all seeds |
| `--save FILE` | Save matches to a file |
| `--max-results N` | Stop after N results; 0 means unlimited |
| `--self-test` | Verify RNG, reverse RNG, and a known bedrock fixture |
| `--help` | Show help |

## Input files

Block positions use one row per block:

```text
X Y Z Bedrock
X Y Z Other
```

The type is optional and defaults to Bedrock. Use Other to mark a non-bedrock block. Valid Y-levels are 1–4 (Nether floor) and 123–126 (Nether roof). Blank lines and lines starting with # are ignored. Up to 200 rows are accepted.

Seed lists are decimal seeds, one per line. Signed and unsigned 64-bit values are supported.

## Notes

- Gather positions from both Nether roof and floor to reduce the candidate count.
- Y-levels 4 and 123 are especially useful.
- The calculation applies to Nether generation in Minecraft 1.18 and later, not the Overworld.
- A full 48-bit scan may take a long time. Use `--seed-list` to test existing candidates and `--save` for long scans.

## Testing

Run `BedrockCracker.exe --self-test` or `ctest --test-dir build -C Release --output-on-failure`.

## License and attribution

The port is derived from the LGPL-3.0 `bedrock_cracker` library by 19MisterX98. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md). The Java RNG reversal routine is translated from the MIT-licensed `next_long_reverser` 0.1.0 crate.
