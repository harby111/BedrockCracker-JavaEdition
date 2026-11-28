# Third-party notices and attribution

## Nether Bedrock Cracker

This C++ port is derived from the `bedrock_cracker` library in:

- Project: https://github.com/19MisterX98/Nether_Bedrock_Cracker
- Upstream author: 19MisterX98
- Reviewed branch: `gui`
- Upstream crate version: `0.2.5`
- License: GNU Lesser General Public License, version 3 (LGPL-3.0)

The C++ source translates the bedrock position hashing and filters, layered 48-bit search, roof/floor seed comparison, and result conversion. The full upstream LGPL-3.0 license is provided in LICENSE.

## next_long_reverser

The Java Random nextLong reversal arithmetic is translated from `next_long_reverser` 0.1.0 by hube12:

- Documentation and source: https://docs.rs/next_long_reverser/0.1.0/next_long_reverser/
- License: MIT

The MIT license notice requires inclusion of its copyright and permission notice with substantial copies. This port uses a mathematical translation; the upstream crate is not linked or bundled. See the crate source for its original notice.

## java_random

The 48-bit Java Random LCG constants and nextLong semantics were cross-checked against the Rust crate `java_random`. This project reimplements the algorithm directly and does not bundle or link that crate.
